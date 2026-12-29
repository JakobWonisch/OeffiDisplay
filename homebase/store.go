package main

import (
	"database/sql"
	"fmt"
	"time"

	_ "modernc.org/sqlite"
)

type Heartbeat struct {
	ID         int64
	ReceivedAt time.Time
	Device     string
	RemoteAddr string
}

type HeartbeatStore struct {
	db *sql.DB
}

func openHeartbeatStore(path string) (*HeartbeatStore, error) {
	db, err := sql.Open("sqlite", path)
	if err != nil {
		return nil, fmt.Errorf("open sqlite %s: %w", path, err)
	}
	db.SetMaxOpenConns(1)

	pragmas := []string{
		"PRAGMA journal_mode=WAL;",
		"PRAGMA busy_timeout=5000;",
		"PRAGMA synchronous=NORMAL;",
	}
	for _, p := range pragmas {
		if _, err := db.Exec(p); err != nil {
			_ = db.Close()
			return nil, fmt.Errorf("exec %q: %w", p, err)
		}
	}

	schema := `
CREATE TABLE IF NOT EXISTS heartbeats (
	id INTEGER PRIMARY KEY AUTOINCREMENT,
	received_at INTEGER NOT NULL,
	device TEXT NOT NULL DEFAULT '',
	remote_addr TEXT NOT NULL DEFAULT ''
);
CREATE INDEX IF NOT EXISTS idx_heartbeats_received_at ON heartbeats(received_at DESC, id DESC);

CREATE TABLE IF NOT EXISTS alert_state (
	id INTEGER PRIMARY KEY CHECK (id = 1),
	alerted_for_heartbeat_id INTEGER NOT NULL DEFAULT 0,
	alerted_at INTEGER NOT NULL DEFAULT 0
);
INSERT OR IGNORE INTO alert_state (id, alerted_for_heartbeat_id, alerted_at) VALUES (1, 0, 0);
`
	if _, err := db.Exec(schema); err != nil {
		_ = db.Close()
		return nil, fmt.Errorf("init schema: %w", err)
	}

	return &HeartbeatStore{db: db}, nil
}

func (s *HeartbeatStore) Close() error {
	return s.db.Close()
}

func (s *HeartbeatStore) Record(receivedAt time.Time, device, remoteAddr string) (int64, error) {
	res, err := s.db.Exec(
		`INSERT INTO heartbeats (received_at, device, remote_addr) VALUES (?, ?, ?)`,
		receivedAt.UTC().Unix(), device, remoteAddr,
	)
	if err != nil {
		return 0, err
	}
	return res.LastInsertId()
}

func (s *HeartbeatStore) Recent(limit int) ([]Heartbeat, error) {
	rows, err := s.db.Query(
		`SELECT id, received_at, device, remote_addr FROM heartbeats ORDER BY received_at DESC, id DESC LIMIT ?`,
		limit,
	)
	if err != nil {
		return nil, err
	}
	defer rows.Close()

	var out []Heartbeat
	for rows.Next() {
		var h Heartbeat
		var ts int64
		if err := rows.Scan(&h.ID, &ts, &h.Device, &h.RemoteAddr); err != nil {
			return nil, err
		}
		h.ReceivedAt = time.Unix(ts, 0).UTC()
		out = append(out, h)
	}
	return out, rows.Err()
}

func (s *HeartbeatStore) Latest() (*Heartbeat, error) {
	list, err := s.Recent(1)
	if err != nil || len(list) == 0 {
		return nil, err
	}
	return &list[0], nil
}

func (s *HeartbeatStore) LastAlertedHeartbeatID() (int64, error) {
	var id int64
	err := s.db.QueryRow(`SELECT alerted_for_heartbeat_id FROM alert_state WHERE id = 1`).Scan(&id)
	return id, err
}

func (s *HeartbeatStore) MarkAlerted(heartbeatID int64, alertedAt time.Time) error {
	_, err := s.db.Exec(
		`UPDATE alert_state SET alerted_for_heartbeat_id = ?, alerted_at = ? WHERE id = 1`,
		heartbeatID, alertedAt.UTC().Unix(),
	)
	return err
}
