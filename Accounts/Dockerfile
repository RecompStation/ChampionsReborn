FROM python:3.13-slim
RUN pip install --no-cache-dir gunicorn==23.0.0
WORKDIR /app
COPY service.py .
USER 1001:1001
CMD ["gunicorn", "--bind", "0.0.0.0:8080", "--workers", "2", "--timeout", "60", "service:create()"]
