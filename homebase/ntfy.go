package main

import (
	"context"
	"fmt"
	"io"
	"log"
	"net/http"
	"strings"
	"time"
)

type NtfyConfig struct {
	URL        string
	Token      string
	User       string
	Pass       string
	Interval   time.Duration
	Grace      time.Duration
	HTTPClient *http.Client
}

func (c NtfyConfig) OverdueThreshold() time.Duration {
	return c.Interval + c.Grace
}

func sendNtfyNotification(ctx context.Context, cfg NtfyConfig, title, body string) error {
	return sendNtfyMessage(ctx, cfg, title, body, "high", "warning,battery")
}

func sendNtfyMessage(ctx context.Context, cfg NtfyConfig, title, body, priority, tags string) error {
	req, err := http.NewRequestWithContext(ctx, http.MethodPost, cfg.URL, strings.NewReader(body))
	if err != nil {
		return fmt.Errorf("build ntfy request: %w", err)
	}
	req.Header.Set("Title", title)
	if priority != "" {
		req.Header.Set("Priority", priority)
	}
	if tags != "" {
		req.Header.Set("Tags", tags)
	}
	if cfg.Token != "" {
		req.Header.Set("Authorization", "Bearer "+cfg.Token)
	} else if cfg.User != "" {
		req.SetBasicAuth(cfg.User, cfg.Pass)
	}

	var client http.Client
	if cfg.HTTPClient != nil {
		client = *cfg.HTTPClient
	} else {
		client.Timeout = 10 * time.Second
	}
	if client.CheckRedirect == nil {
		// Reject redirects that downgrade POST to GET (301/302/303), which
		// would otherwise return 200 without publishing the notification.
		// Allow 307/308 redirects that preserve POST and its body.
		client.CheckRedirect = func(req *http.Request, via []*http.Request) error {
			if req.Method != http.MethodPost {
				return http.ErrUseLastResponse
			}
			if len(via) > 0 && via[0].URL.Scheme == "https" && req.URL.Scheme != "https" {
				return http.ErrUseLastResponse
			}
			if len(via) >= 10 {
				return fmt.Errorf("stopped after %d redirects", len(via))
			}
			return nil
		}
	}
	resp, err := client.Do(req)
	if err != nil {
		return fmt.Errorf("ntfy post: %w", err)
	}
	defer resp.Body.Close()
	_, _ = io.Copy(io.Discard, io.LimitReader(resp.Body, 4096))

	if resp.StatusCode < 200 || resp.StatusCode >= 300 {
		return fmt.Errorf("ntfy returned HTTP %d", resp.StatusCode)
	}
	return nil
}

func formatTheftBeaconNotification(device, remoteIP string, wifiCount int, ts time.Time) (title, body, priority, tags string) {
	return "Öffi Display Diebstahl-Alarm",
		fmt.Sprintf("Theft beacon from %s via %s at %s (%d Wi-Fi networks scanned).",
			device, remoteIP, ts.UTC().Format("2006-01-02 15:04:05 UTC"), wifiCount),
		"urgent",
		"rotating_light,warning"
}

func sendTheftBeaconNotification(ctx context.Context, cfg NtfyConfig, device, remoteIP string, wifiCount int, ts time.Time) error {
	title, body, priority, tags := formatTheftBeaconNotification(device, remoteIP, wifiCount, ts)
	return sendNtfyMessage(ctx, cfg, title, body, priority, tags)
}

func buildTestNtfyNotification(kind string, now time.Time) (normKind, title, body, priority, tags string, ok bool) {
	ts := now.UTC().Format("2006-01-02 15:04:05 UTC")
	switch strings.TrimSpace(strings.ToLower(kind)) {
	case "", "test":
		return "test",
			"[TEST] Öffi Display Homebase",
			fmt.Sprintf("Test-Benachrichtigung von Öffi Display Homebase (%s).", ts),
			"default",
			"white_check_mark",
			true
	case "battery":
		lastPing := now.Add(-75 * time.Minute).UTC().Format("2006-01-02 15:04:05 UTC")
		return "battery",
			"[TEST] Öffi Display offline",
			fmt.Sprintf("No heartbeat for 1h 15m (last ping: %s). Battery may be empty.", lastPing),
			"high",
			"warning,battery",
			true
	case "theft":
		t, b, p, tg := formatTheftBeaconNotification("aa:bb:cc:dd:ee:ff", "198.51.100.1", 3, now)
		return "theft", "[TEST] " + t, b, p, tg, true
	default:
		return "", "", "", "", "", false
	}
}

// checkOverdue inspects the latest heartbeat and sends a single ntfy alert
// once the device is more than Interval+Grace overdue. Returns true if an
// alert was sent.
func checkOverdue(ctx context.Context, store *HeartbeatStore, cfg NtfyConfig, now time.Time) (bool, error) {
	if cfg.URL == "" {
		return false, nil
	}
	latest, err := store.Latest()
	if err != nil {
		return false, err
	}
	if latest == nil {
		return false, nil
	}
	age := now.Sub(latest.ReceivedAt)
	if age <= cfg.OverdueThreshold() {
		return false, nil
	}
	lastAlertedID, err := store.LastAlertedHeartbeatID()
	if err != nil {
		return false, err
	}
	if lastAlertedID == latest.ID {
		return false, nil
	}

	msg := fmt.Sprintf(
		"No heartbeat for %s (last ping: %s). Battery may be empty.",
		formatDurationShort(age),
		latest.ReceivedAt.UTC().Format("2006-01-02 15:04:05 UTC"),
	)
	if err := sendNtfyNotification(ctx, cfg, "Öffi Display offline", msg); err != nil {
		return false, err
	}
	if err := store.MarkAlerted(latest.ID, now); err != nil {
		return true, err
	}
	return true, nil
}

func startOverdueMonitor(ctx context.Context, store *HeartbeatStore, cfg NtfyConfig, pollEvery time.Duration) {
	if cfg.URL == "" {
		log.Print("NTFY_URL unset — overdue heartbeat notifications disabled")
		return
	}
	log.Printf("overdue monitor active: threshold=%s (interval=%s + grace=%s), poll=%s",
		cfg.OverdueThreshold(), cfg.Interval, cfg.Grace, pollEvery)

	go func() {
		ticker := time.NewTicker(pollEvery)
		defer ticker.Stop()
		for {
			select {
			case <-ctx.Done():
				return
			case <-ticker.C:
				sent, err := checkOverdue(ctx, store, cfg, time.Now().UTC())
				if err != nil {
					log.Printf("overdue check error: %v", err)
				} else if sent {
					log.Printf("sent overdue ntfy notification to %s", cfg.URL)
				}
			}
		}
	}()
}

func formatDurationShort(d time.Duration) string {
	if d < 0 {
		d = 0
	}
	totalSec := int64(d.Seconds())
	if totalSec < 60 {
		return fmt.Sprintf("%ds", totalSec)
	}
	mins := totalSec / 60
	if mins < 60 {
		return fmt.Sprintf("%dm", mins)
	}
	hours := mins / 60
	remMins := mins % 60
	if hours < 24 {
		if remMins == 0 {
			return fmt.Sprintf("%dh", hours)
		}
		return fmt.Sprintf("%dh %dm", hours, remMins)
	}
	days := hours / 24
	remHours := hours % 24
	if remHours == 0 {
		return fmt.Sprintf("%dd", days)
	}
	return fmt.Sprintf("%dd %dh", days, remHours)
}
