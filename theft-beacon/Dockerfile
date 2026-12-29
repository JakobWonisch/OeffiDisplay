# Static binary on scratch: minimal image, no shell, CA certs included for outbound ntfy HTTPS.
FROM golang:1.24-alpine AS build
RUN apk add --no-cache ca-certificates
WORKDIR /app
COPY go.mod go.sum ./
RUN go mod download
COPY *.go ./
RUN CGO_ENABLED=0 go build -trimpath -ldflags="-s -w" -o /theft-beacon .

FROM scratch
COPY --from=build /etc/ssl/certs/ca-certificates.crt /etc/ssl/certs/
COPY --from=build /theft-beacon /theft-beacon
EXPOSE 8080
ENTRYPOINT ["/theft-beacon"]
