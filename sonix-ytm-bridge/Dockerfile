FROM python:3.12-alpine

RUN apk add --no-cache ffmpeg

WORKDIR /app
COPY requirements.txt .
RUN pip install --no-cache-dir -r requirements.txt

COPY bridge.py auth_cli.py ./

EXPOSE 8765
CMD ["python", "bridge.py", "--host", "0.0.0.0", "--port", "8765", "--auth", "/data/oauth.json"]
