import { createHash, randomBytes, randomUUID } from "node:crypto";
import { BadRequest, messages, validateSnapshot } from "../../server/reminder-core.mjs";

export type Claim = { device: string; id: string; at: number; lease: string; revision: string };
export type Job = Claim & {
	deadline: number;
	title: string;
	body: string;
	language: string;
	attempts: number;
	subscription: string;
};
const digest = (value: string) => createHash("sha256").update(value).digest("hex");

export class D1ReminderStore {
	constructor(readonly db: D1Database) {}
	async register(now = Date.now()) {
		const deviceId = randomUUID(),
			token = randomBytes(32).toString("base64url");
		const result = await this.db
			.prepare(
				"INSERT INTO devices SELECT ?,?,NULL,'en',?,? WHERE (SELECT count(*) FROM devices)<10000 RETURNING id",
			)
			.bind(deviceId, digest(token), now, randomUUID())
			.first();
		if (!result) {
			throw new BadRequest("Device capacity reached");
		}
		return { deviceId, token };
	}
	async authenticate(id: string, token: string | undefined) {
		if (!token || token.length > 200) {
			return false;
		}
		return Boolean(
			await this.db
				.prepare("SELECT id FROM devices WHERE id=? AND token=?")
				.bind(id, digest(token))
				.first(),
		);
	}
	async rateLimit(bucket: string, limit: number, now = Date.now()) {
		const hour = Math.floor(now / 3_600_000);
		return Boolean(
			await this.db
				.prepare(
					"INSERT INTO request_rates VALUES (?,1,?) ON CONFLICT(bucket) DO UPDATE SET count=count+1 WHERE count<? RETURNING count",
				)
				.bind(digest(bucket + ":" + hour), (hour + 1) * 3_600_000, limit)
				.first(),
		);
	}
	async replace(id: string, raw: unknown, now = Date.now()) {
		const body = validateSnapshot(raw, now),
			revision = randomUUID();
		// Set-based insertion keeps even large snapshots to three D1 statements.
		await this.db.batch([
			this.db
				.prepare("UPDATE devices SET subscription=?,language=?,updated=?,revision=? WHERE id=?")
				.bind(JSON.stringify(body.subscription), body.language, now, revision, id),
			this.db.prepare("DELETE FROM jobs WHERE device=? AND state!='sent'").bind(id),
			this.db
				.prepare(
					"INSERT OR IGNORE INTO jobs (device,id,at,deadline,title,body,language,available,revision) " +
						"SELECT ?,json_extract(a.value,'$.id')||':'||o.key," +
						"json_extract(a.value,'$.deadline')-o.value*1000,json_extract(a.value,'$.deadline')," +
						"json_extract(a.value,'$.course')||' | '||json_extract(a.value,'$.title')," +
						"json_extract(?, '$['||o.key||']'),?,json_extract(a.value,'$.deadline')-o.value*1000,? " +
						"FROM json_each(?) a CROSS JOIN json_each(?) o " +
						"WHERE json_extract(a.value,'$.isCompleted')=0 AND json_extract(a.value,'$.deadline')-o.value*1000>?",
				)
				.bind(
					id,
					JSON.stringify(messages[body.language === "fa" ? "fa" : "en"]),
					body.language,
					revision,
					JSON.stringify(body.assignments),
					JSON.stringify(messages.offsets),
					now,
				),
		]);
	}
	async reserve(now = Date.now(), limit = 50) {
		const result = await this.db
			.prepare(
				"UPDATE jobs SET state='queued',available=?,lease=? WHERE rowid IN (" +
					"SELECT rowid FROM jobs WHERE state IN ('pending','queued','sending') AND available<=? AND at+300000>? AND deadline>? ORDER BY available LIMIT ?) " +
					"RETURNING device,id,at,lease,revision",
			)
			.bind(now + 120_000, randomUUID(), now, now, now, limit)
			.all<Claim>();
		return result.results;
	}
	async begin(claim: Claim, now = Date.now()) {
		return this.db
			.prepare(
				"UPDATE jobs SET state='sending',available=?,attempts=attempts+1 " +
					"WHERE device=? AND id=? AND at=? AND lease=? AND revision=? AND state='queued' AND at+300000>? AND deadline>? " +
					"AND EXISTS (SELECT 1 FROM devices WHERE devices.id=jobs.device AND devices.revision=jobs.revision) " +
					"RETURNING *, (SELECT subscription FROM devices WHERE devices.id=jobs.device) AS subscription",
			)
			.bind(now + 120_000, claim.device, claim.id, claim.at, claim.lease, claim.revision, now, now)
			.first<Job>();
	}
	async finish(job: Job, state: string, available = 0) {
		await this.db
			.prepare(
				"UPDATE jobs SET state=?,available=? WHERE device=? AND id=? AND at=? AND lease=? AND revision=?",
			)
			.bind(state, available, job.device, job.id, job.at, job.lease, job.revision)
			.run();
	}
	async remove(id: string, revision?: string) {
		await (
			revision
				? this.db.prepare("DELETE FROM devices WHERE id=? AND revision=?").bind(id, revision)
				: this.db.prepare("DELETE FROM devices WHERE id=?").bind(id)
		).run();
	}
	async prune(now = Date.now()) {
		await this.db.batch([
			this.db.prepare("DELETE FROM jobs WHERE at<=?").bind(now - 300_000),
			this.db.prepare("DELETE FROM devices WHERE updated<?").bind(now - 180 * 86_400_000),
			this.db.prepare("DELETE FROM request_rates WHERE expires<=?").bind(now),
		]);
	}
}
