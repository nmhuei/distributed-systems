from datetime import datetime, timezone
import logging
import os
import threading


class StoreError(RuntimeError):
    pass


class ScoreStore:
    def __init__(self):
        self._lock = threading.Lock()
        self._memory = []
        self._client = None
        self.backend = "memory"
        if os.environ.get("GAE_ENV") == "standard" or os.environ.get("DATASTORE_EMULATOR_HOST"):
            from google.cloud import datastore
            self._client = datastore.Client()
            self.backend = "datastore"

    def add_score(self, player, difficulty, seconds):
        now = datetime.now(timezone.utc).isoformat()
        entry = {
            "player": player,
            "difficulty": difficulty,
            "seconds": int(seconds),
            "created_at": now,
        }
        if self._client is not None:
            try:
                from google.cloud import datastore
                key = self._client.key("Score")
                entity = datastore.Entity(key=key)
                entity.update(entry)
                self._client.put(entity)
                return entry
            except Exception as exc:
                logging.exception("Datastore write failed")
                raise StoreError("score storage unavailable") from exc
        with self._lock:
            self._memory.append(entry)
        return entry

    def top_scores(self, difficulty=None, limit=10):
        if self._client is not None:
            try:
                from google.cloud.datastore.query import PropertyFilter
                query = self._client.query(kind="Score")
                if difficulty:
                    query.add_filter(filter=PropertyFilter("difficulty", "=", difficulty))
                query.order = ["seconds", "created_at"]
                return [
                    {
                        "player": e["player"],
                        "difficulty": e["difficulty"],
                        "seconds": int(e["seconds"]),
                        "created_at": str(e.get("created_at", "")),
                    }
                    for e in query.fetch(limit=limit)
                ]
            except Exception as exc:
                logging.exception("Datastore query failed")
                raise StoreError("score storage unavailable") from exc
        with self._lock:
            rows = [r for r in self._memory if not difficulty or r["difficulty"] == difficulty]
        rows.sort(key=lambda r: (r["seconds"], r["created_at"]))
        return rows[:limit]
