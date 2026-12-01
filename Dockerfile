FROM node:22-bookworm-slim
ENV NODE_ENV=production
ENV HOST=0.0.0.0
WORKDIR /app/backend
COPY backend/package.json backend/package-lock.json ./
RUN npm ci --omit=dev --ignore-scripts
COPY backend/*.mjs ./
COPY personality.json /app/personality.json
USER node
EXPOSE 8787
CMD ["node", "server.mjs"]
