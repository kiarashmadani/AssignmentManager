PRAGMA foreign_keys = ON;
CREATE TABLE devices (
 id TEXT PRIMARY KEY, token TEXT NOT NULL, subscription TEXT,
 language TEXT NOT NULL, updated INTEGER NOT NULL, revision TEXT NOT NULL
);
CREATE INDEX devices_updated ON devices(updated);
CREATE TABLE jobs (
 device TEXT NOT NULL REFERENCES devices(id) ON DELETE CASCADE,
 id TEXT NOT NULL, at INTEGER NOT NULL, deadline INTEGER NOT NULL,
 title TEXT NOT NULL, body TEXT NOT NULL, language TEXT NOT NULL,
 state TEXT NOT NULL DEFAULT 'pending', available INTEGER NOT NULL,
 attempts INTEGER NOT NULL DEFAULT 0, lease TEXT, revision TEXT NOT NULL,
 PRIMARY KEY(device,id,at)
);
CREATE INDEX jobs_ready ON jobs(state,available);
CREATE INDEX jobs_expired ON jobs(at);
CREATE TABLE request_rates (bucket TEXT PRIMARY KEY, count INTEGER NOT NULL, expires INTEGER NOT NULL);
CREATE INDEX rates_expired ON request_rates(expires);
