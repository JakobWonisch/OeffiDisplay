FROM python:3.14-rc-alpine

COPY requirements.txt /

RUN pip install -r /requirements.txt

COPY oeffi-proxy.py stop-divas.csv /app/
WORKDIR /app

CMD ["gunicorn", "-w 4", "-b 0.0.0.0", "oeffi-proxy:app"]