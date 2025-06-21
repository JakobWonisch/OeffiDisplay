Build:

```
docker build -t jakob/oeffi-proxy .
```

Start and keep running:

```
docker run -d --name oeffi -p 9015:8000 --restart always jakob/oeffi-proxy
```