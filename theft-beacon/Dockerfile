# Static binary on scratch: ~8 MB image, no shell, nothing to attack.
FROM golang:1.24-alpine AS build
WORKDIR /app
COPY go.mod main.go ./
RUN CGO_ENABLED=0 go build -trimpath -ldflags="-s -w" -o /theft-beacon .

FROM scratch
COPY --from=build /theft-beacon /theft-beacon
EXPOSE 8080
ENTRYPOINT ["/theft-beacon"]
