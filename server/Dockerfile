FROM node:24-bookworm-slim
WORKDIR /app
COPY server/package*.json ./server/
RUN cd server && npm ci --omit=dev
COPY server/ ./server/
COPY notifications/messages.json ./notifications/messages.json
RUN mkdir -p /app/data && chown node:node /app/data
USER node
ENV HOST=0.0.0.0 PORT=8080 DB_PATH=/app/data/reminders.sqlite
EXPOSE 8080
WORKDIR /app/server
CMD ["node", "index.mjs"]
