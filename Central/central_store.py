"""Central's database (Docs/Design/77-central-accounts-and-hosted-worlds.md, 4.1): its own Postgres database, never a
world's, reached the way every RATW tool reaches Postgres (tools/world_db.py: Database/.env for the server and the
passwords, psycopg 3, world_db.Pool, world_db.migrate). Central is not a world, so it is not in Database/worlds.json.

  RATW_CENTRAL_DBNAME  the database (default ratw_central)
  RATW_CENTRAL_ROLE    the RATW role it connects as (default owner: on this laptop, for development; the box gets a
                       role of its own in Phase 7)
  RATW_CENTRAL_HOST/RATW_CENTRAL_PORT  another server (default RATW_DB_HOST/RATW_DB_PORT, 127.0.0.1:5433)

Every time is written from central's own clock (an epoch float, turned into timestamptz here), so tests can move it.
"""
from __future__ import annotations

import datetime as dt
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / 'tools'))
import world_db  # noqa: E402

MIGRATIONS = HERE / 'migrations'
WORLD_DATABASES = frozenset({'ratw_prod', 'ratw_ridgemere2', 'ratw_dev'})


class Conflict(Exception):
    """A unique name or username already taken (or reserved)."""


def ts(epoch: float) -> dt.datetime:
    return dt.datetime.fromtimestamp(epoch, dt.timezone.utc)


def epoch(value: dt.datetime | None) -> float | None:
    return None if value is None else value.timestamp()


def conninfo(dbname: str | None = None, role: str | None = None) -> dict:
    s = world_db.settings()
    dbname = dbname or s.get('RATW_CENTRAL_DBNAME', 'ratw_central')
    role = role or s.get('RATW_CENTRAL_ROLE', 'owner')
    if dbname in WORLD_DATABASES or dbname in {w['database'] for w in world_db.worlds()}:
        raise world_db.DatabaseError(f'{dbname} is a world database; central keeps its own (ratw_central).')
    password = s.get(f'RATW_{role.upper()}_PASSWORD')
    if not password:
        raise world_db.DatabaseError(f'No password for ratw_{role} in Database/.env (in a git worktree, which has no '
                                     ".env of its own, export the main checkout's: set -a; . MAIN/Database/.env; set +a).")
    return {'host': s.get('RATW_CENTRAL_HOST', s.get('RATW_DB_HOST', '127.0.0.1')),
            'port': s.get('RATW_CENTRAL_PORT', s.get('RATW_DB_PORT', '5433')), 'dbname': dbname,
            'user': f'ratw_{role}', 'password': password, 'application_name': 'ratw-central', 'connect_timeout': '5'}


def migration_files() -> list[tuple[str, str, str]]:
    found = []
    for path in sorted(MIGRATIONS.glob('*.sql')):
        version, _, name = path.stem.partition('_')
        found.append((f'central-{version}', name, path.read_text(encoding='utf-8')))
    return found


def create_database(dbname: str, owner: str = 'ratw_owner') -> bool:
    """Creates central's database with the Postgres superuser from Database/.env (no role is made or changed). False if
    it exists already."""
    from psycopg import sql
    conninfo(dbname)                                  # (Refuses a world's database.)
    with world_db.superuser() as su:
        if su.execute('SELECT 1 FROM pg_database WHERE datname = %s', (dbname,)).fetchone():
            return False
        su.execute(sql.SQL('CREATE DATABASE {} OWNER {}').format(sql.Identifier(dbname), sql.Identifier(owner)))
        su.execute(sql.SQL('REVOKE ALL ON DATABASE {} FROM PUBLIC').format(sql.Identifier(dbname)))
    return True


def drop_database(dbname: str) -> None:
    from psycopg import sql
    conninfo(dbname)
    with world_db.superuser() as su:
        su.execute(sql.SQL('DROP DATABASE IF EXISTS {} WITH (FORCE)').format(sql.Identifier(dbname)))


ACCOUNT = ('id, username, password, created_at, banned, host, admin, quickened_at, quickened_world, '
           'quickened_announced_at')
WOLF = ('id, account_id, name, name_key, sex, age, appearance, family, profile, choices, revision, created_at, updated_at, '
        'quickened')
SESSION = 'id, account_id, access_expires, refresh_expires, remember, created_at, refreshed_at'


def _account(row) -> dict | None:
    if row is None:
        return None
    keys = ACCOUNT.split(', ')
    out = dict(zip(keys, row))
    for key in ('created_at', 'quickened_at', 'quickened_announced_at'):
        out[key] = epoch(out[key])
    return out


def _wolf(row) -> dict | None:
    if row is None:
        return None
    out = dict(zip(WOLF.split(', '), row))
    out['created_at'], out['updated_at'] = epoch(out['created_at']), epoch(out['updated_at'])
    return out


def _session(row) -> dict | None:
    if row is None:
        return None
    out = dict(zip(SESSION.split(', '), row))
    for key in ('access_expires', 'refresh_expires', 'created_at', 'refreshed_at'):
        out[key] = epoch(out[key])
    return out


class Store:
    def __init__(self, dbname: str | None = None, role: str | None = None, pool_size: int = 8):
        self.info = conninfo(dbname, role)
        import psycopg
        self._pool = world_db.Pool(self.info['dbname'], role or 'owner', size=pool_size,
                                   connect_fn=lambda: psycopg.connect(autocommit=True, **self.info))

    def connection(self):
        return self._pool.connection()

    def close(self):
        self._pool.close()

    def migrate(self) -> list[str]:
        with self.connection() as conn:
            return world_db.migrate(conn, migration_files())

    # ---------------------------------------------------------------- Accounts

    def reserved(self, conn, kind: str, key: str, now: float) -> bool:
        return conn.execute('SELECT 1 FROM central.reserved_names WHERE kind = %s AND name_key = %s AND until > %s',
                            (kind, key, ts(now))).fetchone() is not None

    def create_account(self, account_id: str, username: str, password: dict, now: float) -> None:
        import psycopg
        with self.connection() as conn, conn.transaction():
            if self.reserved(conn, 'username', username, now):
                raise Conflict('username')
            try:
                conn.execute('INSERT INTO central.accounts (id, username, password, created_at, age_checked_at) '
                             'VALUES (%s, %s, %s, %s, %s)',
                             (account_id, username, world_db.Jsonb(password), ts(now), ts(now)))
            except psycopg.errors.UniqueViolation as error:
                raise Conflict('username') from error

    def account_by_username(self, username: str) -> dict | None:
        with self.connection() as conn:
            return _account(conn.execute(f'SELECT {ACCOUNT} FROM central.accounts WHERE username = %s',
                                         (username,)).fetchone())

    def account(self, account_id: str) -> dict | None:
        with self.connection() as conn:
            return _account(conn.execute(f'SELECT {ACCOUNT} FROM central.accounts WHERE id = %s',
                                         (account_id,)).fetchone())

    def set_flags(self, account_id: str, **flags: bool) -> bool:
        allowed = {k: bool(v) for k, v in flags.items() if k in ('banned', 'host', 'admin')}
        if not allowed:
            return False
        with self.connection() as conn:
            sets = ', '.join(f'{k} = %s' for k in allowed)
            return conn.execute(f'UPDATE central.accounts SET {sets} WHERE id = %s',
                                (*allowed.values(), account_id)).rowcount == 1

    def set_password(self, account_id: str, password: dict) -> bool:
        with self.connection() as conn:
            return conn.execute('UPDATE central.accounts SET password = %s WHERE id = %s',
                                (world_db.Jsonb(password), account_id)).rowcount == 1

    def delete_account(self, account_id: str, now: float, reserve_until: float) -> dict | None:
        """Removes the account, its sessions and wolves; reserves its username and wolves' names until then; lists
        the wolves for the worlds to forget. Returns {"username", "wolves": [ids]} or None if there was none."""
        with self.connection() as conn, conn.transaction():
            row = conn.execute('SELECT username FROM central.accounts WHERE id = %s FOR UPDATE',
                               (account_id,)).fetchone()
            if row is None:
                return None
            wolves = conn.execute('SELECT id, name_key FROM central.wolves WHERE account_id = %s',
                                  (account_id,)).fetchall()
            upsert = ('INSERT INTO central.reserved_names (kind, name_key, until) VALUES (%s, %s, %s) '
                      'ON CONFLICT (kind, name_key) DO UPDATE SET until = GREATEST(central.reserved_names.until, '
                      'EXCLUDED.until)')
            conn.execute(upsert, ('username', row[0], ts(reserve_until)))
            for wolf_id, key in wolves:
                conn.execute(upsert, ('wolf', key, ts(reserve_until)))
                conn.execute('INSERT INTO central.deleted_wolves (wolf_id, deleted_at) VALUES (%s, %s) '
                             'ON CONFLICT DO NOTHING', (wolf_id, ts(now)))
            # Its hosted worlds go with it: removed, as from the Host page (official worlds have no host account).
            conn.execute('UPDATE central.worlds SET removed = true, delisted = true, last_heartbeat = NULL, '
                         'reachable = false WHERE host_account = %s', (account_id,))
            conn.execute('DELETE FROM central.accounts WHERE id = %s', (account_id,))
            return {'username': row[0], 'wolves': [w for w, _ in wolves]}

    def delete_wolf(self, account_id: str, wolf_id: str, now: float, reserve_until: float) -> bool:
        """Removes one wolf of the account (the user, 2026-11-07: a wolf may go without its account); reserves its name
        until then and lists it for the worlds to forget. False if the account has no such wolf."""
        with self.connection() as conn, conn.transaction():
            row = conn.execute('SELECT name_key FROM central.wolves WHERE id = %s AND account_id = %s FOR UPDATE',
                               (wolf_id, account_id)).fetchone()
            if row is None:
                return False
            conn.execute('INSERT INTO central.reserved_names (kind, name_key, until) VALUES (%s, %s, %s) '
                         'ON CONFLICT (kind, name_key) DO UPDATE SET until = GREATEST(central.reserved_names.until, '
                         'EXCLUDED.until)', ('wolf', row[0], ts(reserve_until)))
            conn.execute('INSERT INTO central.deleted_wolves (wolf_id, deleted_at) VALUES (%s, %s) ON CONFLICT DO NOTHING',
                         (wolf_id, ts(now)))
            conn.execute('DELETE FROM central.wolves WHERE id = %s', (wolf_id,))
            return True

    def deleted_wolves(self, since: float = 0) -> list[str]:
        with self.connection() as conn:
            return [r[0] for r in conn.execute('SELECT wolf_id FROM central.deleted_wolves WHERE deleted_at >= %s '
                                               'ORDER BY deleted_at, wolf_id', (ts(since),)).fetchall()]

    # ---------------------------------------------------------------- Sessions

    def create_session(self, session_id: str, account_id: str, access_hash: str, access_expires: float,
                       refresh_hash: str, refresh_expires: float, remember: bool, now: float) -> None:
        with self.connection() as conn:
            conn.execute('INSERT INTO central.sessions (id, account_id, access_hash, access_expires, refresh_hash, '
                         'refresh_expires, remember, created_at, refreshed_at) VALUES (%s,%s,%s,%s,%s,%s,%s,%s,%s)',
                         (session_id, account_id, access_hash, ts(access_expires), refresh_hash,
                          ts(refresh_expires), remember, ts(now), ts(now)))

    def session_by_access(self, access_hash: str) -> dict | None:
        with self.connection() as conn:
            return _session(conn.execute(f'SELECT {SESSION} FROM central.sessions WHERE access_hash = %s',
                                         (access_hash,)).fetchone())

    def refresh(self, refresh_hash: str, now: float, access_hash: str, access_expires: float, new_refresh: str,
                expires_for) -> tuple[str, dict | None]:
        """Swaps a session's tokens for new ones. ("ok", session) on success; ("reused", None) if the token was
        already spent (the session is ended); ("expired" | "unknown", None) otherwise."""
        with self.connection() as conn, conn.transaction():
            row = conn.execute(f'SELECT {SESSION} FROM central.sessions WHERE refresh_hash = %s FOR UPDATE',
                               (refresh_hash,)).fetchone()
            if row is None:
                spent = conn.execute('SELECT session_id FROM central.spent_refresh WHERE refresh_hash = %s',
                                     (refresh_hash,)).fetchone()
                if spent is None:
                    return 'unknown', None
                conn.execute('DELETE FROM central.sessions WHERE id = %s', (spent[0],))
                return 'reused', None
            session = _session(row)
            if session['refresh_expires'] <= now:
                conn.execute('DELETE FROM central.sessions WHERE id = %s', (session['id'],))
                return 'expired', None
            expires = expires_for(session)          # (The new refresh token's end: the session's own rule.)
            conn.execute('INSERT INTO central.spent_refresh (refresh_hash, session_id, expires_at) VALUES (%s,%s,%s)',
                         (refresh_hash, session['id'], ts(session['refresh_expires'])))
            conn.execute('UPDATE central.sessions SET access_hash = %s, access_expires = %s, refresh_hash = %s, '
                         'refresh_expires = %s, refreshed_at = %s WHERE id = %s',
                         (access_hash, ts(access_expires), new_refresh, ts(expires), ts(now), session['id']))
            session.update(access_expires=access_expires, refresh_expires=expires, refreshed_at=now)
            return 'ok', session

    def end_session(self, session_id: str) -> None:
        with self.connection() as conn:
            conn.execute('DELETE FROM central.sessions WHERE id = %s', (session_id,))

    def end_sessions(self, account_id: str) -> int:
        with self.connection() as conn:
            return conn.execute('DELETE FROM central.sessions WHERE account_id = %s', (account_id,)).rowcount

    # ---------------------------------------------------------------- Wolves

    def wolves(self, account_id: str) -> list[dict]:
        with self.connection() as conn:
            return [_wolf(r) for r in conn.execute(f'SELECT {WOLF} FROM central.wolves WHERE account_id = %s '
                                                   'ORDER BY created_at, id', (account_id,)).fetchall()]

    def wolf(self, wolf_id: str) -> dict | None:
        with self.connection() as conn:
            return _wolf(conn.execute(f'SELECT {WOLF} FROM central.wolves WHERE id = %s', (wolf_id,)).fetchone())

    def name_free(self, name_key: str, now: float) -> bool:
        with self.connection() as conn:
            return not self.reserved(conn, 'wolf', name_key, now) and conn.execute(
                'SELECT 1 FROM central.wolves WHERE name_key = %s', (name_key,)).fetchone() is None

    def create_wolf(self, wolf: dict, limit: int, now: float) -> str | None:
        """Adds the wolf unless the account has `limit` already ("full") or the name is taken or reserved
        (Conflict). None on success."""
        import psycopg
        with self.connection() as conn, conn.transaction():
            conn.execute('SELECT 1 FROM central.accounts WHERE id = %s FOR UPDATE', (wolf['account_id'],))
            have = conn.execute('SELECT count(*) FROM central.wolves WHERE account_id = %s',
                                (wolf['account_id'],)).fetchone()[0]
            if have >= limit:
                return 'full'
            if self.reserved(conn, 'wolf', wolf['name_key'], now):
                raise Conflict('name')
            try:
                conn.execute('INSERT INTO central.wolves (id, account_id, name, name_key, sex, age, appearance, '
                             'family, profile, choices, revision, created_at, updated_at, quickened) '
                             'VALUES (%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,1,%s,%s,%s)',
                             (wolf['id'], wolf['account_id'], wolf['name'], wolf['name_key'], wolf['sex'],
                              wolf['age'], world_db.Jsonb(wolf['appearance']), wolf['family'],
                              world_db.Jsonb(wolf['profile']), world_db.Jsonb(wolf.get('choices') or {}), ts(now), ts(now),
                              wolf.get('quickened') is True))
            except psycopg.errors.UniqueViolation as error:
                raise Conflict('name') from error
        return None

    def update_wolf(self, wolf_id: str, revision: int, now: float, appearance=None, profile=None,
                    choices=None) -> dict | None:
        """Changes the look, the profile and/or the choices (strengths and tie) if the wolf is still at `revision`;
        the wolf afterwards, or None if it changed meanwhile (or is gone)."""
        sets, values = ['revision = revision + 1', 'updated_at = %s'], [ts(now)]
        if choices is not None:
            sets.append('choices = %s')
            values.append(world_db.Jsonb(choices))
        if appearance is not None:
            sets.append('appearance = %s')
            values.append(world_db.Jsonb(appearance))
        if profile is not None:
            sets.append('profile = %s')
            values.append(world_db.Jsonb(profile))
        with self.connection() as conn:
            row = conn.execute(f'UPDATE central.wolves SET {", ".join(sets)} WHERE id = %s AND revision = %s '
                               f'RETURNING {WOLF}', (*values, wolf_id, revision)).fetchone()
            return _wolf(row)

    # ---------------------------------------------------------------- Worlds and tickets

    def add_world(self, world_id: str, name: str, kind: str, now: float, host_account: str | None = None,
                  address: str | None = None, port: int | None = None, listing: dict | None = None) -> None:
        with self.connection() as conn:
            conn.execute('INSERT INTO central.worlds (id, name, kind, host_account, created_at, address, port, listing) '
                         'VALUES (%s, %s, %s, %s, %s, %s, %s, %s)',
                         (world_id, name, kind, host_account, ts(now), address, port, world_db.Jsonb(listing or {})))

    def set_world(self, world_id: str, address: str | None = None, port: int | None = None,
                  listing: dict | None = None, delisted: bool | None = None) -> bool:
        """Changes a world's address, listing fields (merged) or delisting by hand. Since Phase 4 an address alone
        lists nothing: a world is listed only by its heartbeat (doc 77, 7). Tests use it to set a world up."""
        sets, values = [], []
        if address is not None:
            sets += ['address = %s', 'port = %s']
            values += [address, port]
        if listing:
            sets.append('listing = listing || %s')
            values.append(world_db.Jsonb(listing))
        if delisted is not None:
            sets.append('delisted = %s')
            values.append(delisted)
        if not sets:
            return self.world(world_id) is not None
        with self.connection() as conn:
            return conn.execute(f'UPDATE central.worlds SET {", ".join(sets)} WHERE id = %s',
                                (*values, world_id)).rowcount == 1

    def set_world_token(self, world_id: str, token_hash: str | None, now: float) -> bool:
        """Gives the world a new host token (by its hash), which revokes the old one; None drops it. Either way the
        world is off the list at once (doc 77, 7: revoking delists): the old token's heartbeat, address and call-back
        are forgotten, so only a heartbeat with the new token, called back again, lists it. A removed world gets
        none."""
        with self.connection() as conn:
            return conn.execute('UPDATE central.worlds SET token_hash = %s, token_created = %s, token_used = NULL, '
                                'last_heartbeat = NULL, reachable = false, checked_at = NULL, check_address = NULL '
                                'WHERE id = %s AND NOT removed',
                                (token_hash, ts(now) if token_hash else None, world_id)).rowcount == 1

    WORLD_FIELDS = ('id', 'name', 'kind', 'host_account', 'delisted', 'address', 'port', 'listing', 'online',
                    'created_at', 'last_heartbeat', 'token_created', 'token_used', 'reachable', 'checked_at',
                    'check_note', 'check_address', 'host_name', 'players', 'removed', 'fingerprints', 'approved',
                    'approved_release', 'approval_note', 'approval_changed_at', 'approval_blocked',
                    'approval_blocked_at')
    WORLD_TIMES = ('created_at', 'last_heartbeat', 'token_created', 'token_used', 'checked_at', 'approval_changed_at',
                   'approval_blocked_at')

    def _world(self, row, extra: tuple = ()) -> dict | None:
        if row is None:
            return None
        out = dict(zip(self.WORLD_FIELDS + extra, row))
        for key in self.WORLD_TIMES:
            out[key] = epoch(out[key])
        return out

    def _worlds_query(self, where: str = '', params: tuple = (), order: str = 'w.created_at, w.id') -> list[dict]:
        columns = ', '.join(f'w.{c}' for c in self.WORLD_FIELDS)
        with self.connection() as conn:
            rows = conn.execute(f'SELECT {columns}, w.token_hash IS NOT NULL, coalesce(a.banned, false) '
                                f'FROM central.worlds w LEFT JOIN central.accounts a ON a.id = w.host_account '
                                f'{where} ORDER BY {order}', params).fetchall()
        return [self._world(r, ('has_token', 'host_banned')) for r in rows]

    def world(self, world_id: str) -> dict | None:
        found = self._worlds_query('WHERE w.id = %s', (world_id,))
        return found[0] if found else None

    def world_by_token(self, token_hash: str) -> dict | None:
        found = self._worlds_query('WHERE w.token_hash = %s', (token_hash,))
        return found[0] if found else None

    def worlds(self) -> list[dict]:
        return self._worlds_query()

    def host_worlds(self, account_id: str) -> list[dict]:
        return self._worlds_query('WHERE w.host_account = %s AND NOT w.removed', (account_id,))

    def listed_worlds(self, now: float, heartbeat_within: float, token_unused: float) -> list[dict]:
        """The list (doc 77, 7): not delisted or removed, a host token that hasn't gone unused too long, a heartbeat
        within `heartbeat_within` seconds, reachable by central's call-back, with an address; and no banned host."""
        return self._worlds_query(
            'WHERE NOT w.delisted AND NOT w.removed AND w.token_hash IS NOT NULL '
            'AND coalesce(w.token_used, w.token_created) > %s AND w.last_heartbeat > %s AND w.reachable '
            'AND w.address IS NOT NULL AND w.port IS NOT NULL AND NOT coalesce(a.banned, false)',
            (ts(now - token_unused), ts(now - heartbeat_within)),
            "(w.kind = 'official') DESC, w.players DESC, w.created_at, w.id")

    def create_host_world(self, world_id: str, name: str, account_id: str, token_hash: str, now: float,
                          most: int) -> bool:
        """A new community world of a host account, with its first token, unless the account has `most` already
        (removed ones don't count). False if it has."""
        with self.connection() as conn, conn.transaction():
            conn.execute('SELECT 1 FROM central.accounts WHERE id = %s FOR UPDATE', (account_id,))
            have = conn.execute('SELECT count(*) FROM central.worlds WHERE host_account = %s AND NOT removed',
                                (account_id,)).fetchone()[0]
            if have >= most:
                return False
            conn.execute("INSERT INTO central.worlds (id, name, kind, host_account, created_at, token_hash, "
                         "token_created) VALUES (%s, %s, 'community', %s, %s, %s, %s)",
                         (world_id, name, account_id, ts(now), token_hash, ts(now)))
            return True

    def remove_world(self, world_id: str) -> bool:
        """Removed for good: delisted and off the list at once, and its token can do nothing more (no new one is
        given to a removed world). The token's hash is kept only so that its world agent is told why (403
        'delisted', "removed by its host") instead of an unknown token."""
        with self.connection() as conn:
            return conn.execute('UPDATE central.worlds SET removed = true, delisted = true, last_heartbeat = NULL, '
                                'reachable = false WHERE id = %s AND NOT removed', (world_id,)).rowcount == 1

    def heartbeat(self, world_id: str, token_hash: str, now: float, address: str, port: int, host_name: str | None,
                  listing: dict, online: list[str], check: dict | None) -> bool:
        """One heartbeat: where it came from, its listing fields (replacing the last ones), the honest online list,
        the token's use, and (if one ran, or the address was refused without one) the call-back's outcome. Written
        only while the world still has the token it was checked with and is neither removed nor delisted (a token
        replaced or revoked during the call-back writes nothing): False if not."""
        sets = ['last_heartbeat = %s', 'token_used = %s', 'address = %s', 'port = %s', 'host_name = %s',
                'listing = %s', 'online = %s', 'players = %s']
        values = [ts(now), ts(now), address, port, host_name, world_db.Jsonb(listing), world_db.Jsonb(online),
                  len(online)]
        if check is not None:
            sets += ['reachable = %s', 'checked_at = %s', 'check_note = %s', 'check_address = %s']
            values += [check['reachable'], ts(now), check['note'], check['address']]
        with self.connection() as conn:
            return conn.execute(f'UPDATE central.worlds SET {", ".join(sets)} WHERE id = %s AND token_hash = %s AND '
                                'NOT removed AND NOT delisted', (*values, world_id, token_hash)).rowcount == 1

    def leave(self, world_id: str, token_hash: str) -> bool:
        """A world's clean shutdown: off the list at once (its next heartbeat brings it back). Only with the world's
        own token (False if it was replaced meanwhile)."""
        with self.connection() as conn:
            return conn.execute('UPDATE central.worlds SET last_heartbeat = NULL WHERE id = %s AND token_hash = %s',
                                (world_id, token_hash)).rowcount == 1

    def banned_accounts(self) -> list[str]:
        with self.connection() as conn:
            return [r[0] for r in conn.execute('SELECT id FROM central.accounts WHERE banned ORDER BY id').fetchall()]

    def record_quickened(self, world_id: str, wolves: list[str], now: float, how: str = 'official') -> list[str]:
        """Quickened for the whole account (doc 49, 9.1), from any world's heartbeat: each account owning one of
        these wolves, if that wolf has a ticket to this world central still keeps (30 days: a world names only its own
        visitors; one named again after its wolf's next visit is taken then), gets Quickened now, from this world,
        unless it has it already, recorded as an accepted unlock (`how`: 'official' or 'community'). The accounts newly
        given it."""
        given = []
        for claim in self.claim_unlocks(world_id, wolves, now):
            if claim['accepted_at'] is None and claim['revoked_at'] is None and \
                    self.accept_unlock(world_id, claim['account_id'], how, None, now):
                given.append(claim['account_id'])
        return given

    # ---------------------------------------------------------------- Approved worlds (doc 77, 7.1)

    RELEASE = 'build, server, agent, fingerprints, rules, manifest, key_id, made_at, added_at, withdrawn_at, withdrawn_note'

    def _release(self, row) -> dict | None:
        if row is None:
            return None
        out = dict(zip(self.RELEASE.split(', '), row))
        for key in ('made_at', 'added_at', 'withdrawn_at'):
            out[key] = epoch(out[key])
        return out

    def add_release(self, manifest: dict, key_id: str, now: float) -> str:
        """A release's manifest (central_releases checked it): 'added'; 'known' if this build is there already with the
        same fingerprints; 'different' if it is there with others (nothing changes: a build id is never reused)."""
        made = manifest.get('made')
        made = ts(made) if isinstance(made, (int, float)) and not isinstance(made, bool) and made > 0 else None
        with self.connection() as conn, conn.transaction():
            row = conn.execute('SELECT server, agent, fingerprints, rules FROM central.releases WHERE build = %s',
                               (manifest['build'],)).fetchone()
            if row is not None:
                same = tuple(row) == tuple(manifest[k] for k in ('server', 'agent', 'fingerprints', 'rules'))
                return 'known' if same else 'different'
            conn.execute('INSERT INTO central.releases (build, server, agent, fingerprints, rules, manifest, key_id, '
                         'made_at, added_at) VALUES (%s,%s,%s,%s,%s,%s,%s,%s,%s)',
                         (manifest['build'], manifest['server'], manifest['agent'], manifest['fingerprints'],
                          manifest['rules'], world_db.Jsonb(manifest), key_id, made, ts(now)))
            return 'added'

    def releases(self) -> list[dict]:
        with self.connection() as conn:
            return [self._release(r) for r in conn.execute(
                f'SELECT {self.RELEASE} FROM central.releases ORDER BY added_at, build').fetchall()]

    def withdraw_release(self, build: str, note: str, now: float) -> bool:
        with self.connection() as conn:
            return conn.execute('UPDATE central.releases SET withdrawn_at = %s, withdrawn_note = %s '
                                'WHERE build = %s AND withdrawn_at IS NULL', (ts(now), note, build)).rowcount == 1

    def set_approval(self, world_id: str, fingerprints: dict | None, approved: bool, release: str | None, note: str,
                     now: float) -> None:
        """Central's verdict at a heartbeat (the time it last changed kept unless it changes now)."""
        with self.connection() as conn:
            conn.execute('UPDATE central.worlds SET fingerprints = %s, approval_changed_at = CASE WHEN approved = %s '
                         'THEN approval_changed_at ELSE %s END, approved = %s, approved_release = %s, '
                         'approval_note = %s WHERE id = %s',
                         (world_db.Jsonb(fingerprints) if fingerprints is not None else None, approved, ts(now),
                          approved, release, note, world_id))

    def block_approval(self, world_id: str, reason: str | None, now: float) -> bool:
        """Holds the world off approval until an admin lets it go (reason None lets it go). Also drops its approval
        at once."""
        with self.connection() as conn:
            if reason is None:
                return conn.execute('UPDATE central.worlds SET approval_blocked = NULL, approval_blocked_at = NULL '
                                    'WHERE id = %s', (world_id,)).rowcount == 1
            return conn.execute('UPDATE central.worlds SET approval_blocked = %s, approval_blocked_at = %s, '
                                'approval_changed_at = CASE WHEN approved THEN %s ELSE approval_changed_at END, '
                                'approved = false, approval_note = %s WHERE id = %s',
                                (reason, ts(now), ts(now), reason, world_id)).rowcount == 1

    def record_play(self, world_id: str, wolves: list[str], seconds: float, now: float) -> None:
        """The accounts of these (counted) wolves have played `seconds` more here."""
        if not wolves or seconds <= 0:
            return
        with self.connection() as conn:
            conn.execute('INSERT INTO central.play (world_id, account_id, seconds, first_at, last_at) '
                         'SELECT %s, account_id, %s, %s, %s FROM central.wolves WHERE id = ANY(%s) GROUP BY account_id '
                         'ON CONFLICT (world_id, account_id) DO UPDATE SET seconds = central.play.seconds + '
                         'EXCLUDED.seconds, last_at = EXCLUDED.last_at',
                         (world_id, float(seconds), ts(now), ts(now), list(wolves)))

    def play_seconds(self, world_id: str, accounts: list[str]) -> dict[str, float]:
        if not accounts:
            return {}
        with self.connection() as conn:
            return {r[0]: r[1] for r in conn.execute(
                'SELECT account_id, seconds FROM central.play WHERE world_id = %s AND account_id = ANY(%s)',
                (world_id, list(accounts))).fetchall()}

    def record_star_claims(self, world_id: str, stars: list[dict], approved: bool, now: float) -> int:
        """A world's stars (its stars.json), each kept as first heard (central's clock, and whether the world was
        approved then). How many were new."""
        if not stars:
            return 0
        added = 0
        with self.connection() as conn, conn.transaction():
            for s in stars:
                world_at = ts(s['at']) if s.get('at') is not None else None
                added += conn.execute(
                    'INSERT INTO central.star_claims (world_id, star_id, giver_wolf, recipient_wolf, kind, counted, '
                    'world_at, heard_at, approved) VALUES (%s,%s,%s,%s,%s,%s,%s,%s,%s) ON CONFLICT DO NOTHING',
                    (world_id, s['id'], s['from'], s['to'], s['kind'], s['counted'], world_at, ts(now),
                     approved)).rowcount
        return added

    def confirm_star(self, world_id: str, giver_account: str, giver_wolf: str, recipient_wolf: str, kind: str,
                     now: float) -> None:
        with self.connection() as conn:
            conn.execute('INSERT INTO central.star_confirmations (world_id, giver_account, giver_wolf, recipient_wolf, '
                         'kind, at) VALUES (%s,%s,%s,%s,%s,%s)',
                         (world_id, giver_account, giver_wolf, recipient_wolf, kind, ts(now)))

    def star_evidence(self, world_id: str, account_id: str) -> tuple[list[tuple], list[tuple]]:
        """The stars this world says the account's wolves received there (counted, and heard while it was approved),
        as (giver wolf, recipient wolf, kind, heard at); and what givers confirmed giving them, as (giver account,
        giver wolf, recipient wolf, kind, at, giver banned)."""
        with self.connection() as conn:
            claims = [(r[0], r[1], r[2], epoch(r[3])) for r in conn.execute(
                'SELECT c.giver_wolf, c.recipient_wolf, c.kind, c.heard_at FROM central.star_claims c '
                'JOIN central.wolves w ON w.id = c.recipient_wolf WHERE c.world_id = %s AND w.account_id = %s '
                'AND c.counted AND c.approved ORDER BY c.heard_at', (world_id, account_id)).fetchall()]
            confirmations = [(r[0], r[1], r[2], r[3], epoch(r[4]), r[5]) for r in conn.execute(
                'SELECT f.giver_account, f.giver_wolf, f.recipient_wolf, f.kind, f.at, coalesce(a.banned, true) '
                'FROM central.star_confirmations f JOIN central.wolves w ON w.id = f.recipient_wolf '
                'LEFT JOIN central.accounts a ON a.id = f.giver_account '
                'WHERE f.world_id = %s AND w.account_id = %s ORDER BY f.at, f.id', (world_id, account_id)).fetchall()]
        return claims, confirmations

    UNLOCK = ('world_id, account_id, wolf_id, tier, first_claimed_at, accepted_at, how, release, note, flagged_at, '
              'flag_reason, revoked_at, revoked_note, checked_at')
    UNLOCK_TIMES = ('first_claimed_at', 'accepted_at', 'flagged_at', 'revoked_at', 'checked_at')

    def _unlock(self, row, extra: tuple = ()) -> dict:
        out = dict(zip(self.UNLOCK.split(', ') + list(extra), row))
        for key in self.UNLOCK_TIMES:
            out[key] = epoch(out[key])
        return out

    def claim_unlocks(self, world_id: str, wolves: list[str], now: float) -> list[dict]:
        """A world's word that these wolves' accounts opened Quickened there: each account owning one of them that has a
        ticket to this world central still keeps (30 days), and hasn't Quickened yet, gets an unlock row (first claimed
        now, if new). The rows of those accounts."""
        if not wolves:
            return []
        with self.connection() as conn, conn.transaction():
            conn.execute(
                'INSERT INTO central.unlocks (world_id, account_id, wolf_id, first_claimed_at) '
                'SELECT DISTINCT ON (w.account_id) %s, w.account_id, w.id, %s FROM central.wolves w '
                'JOIN central.accounts a ON a.id = w.account_id '
                'WHERE w.id = ANY(%s) AND a.quickened_at IS NULL AND EXISTS ('
                '    SELECT 1 FROM central.tickets t WHERE t.wolf_id = w.id AND t.world_id = %s) '
                'ORDER BY w.account_id, w.id ON CONFLICT DO NOTHING', (world_id, ts(now), list(wolves), world_id))
            columns = ', '.join(f'u.{c}' for c in self.UNLOCK.split(', '))
            return [self._unlock(r) for r in conn.execute(
                f'SELECT {columns} FROM central.unlocks u JOIN central.accounts a ON a.id = u.account_id '
                'WHERE u.world_id = %s AND a.quickened_at IS NULL AND u.account_id IN ('
                '    SELECT account_id FROM central.wolves WHERE id = ANY(%s)) ORDER BY u.first_claimed_at, u.account_id',
                (world_id, list(wolves))).fetchall()]

    def accept_unlock(self, world_id: str, account_id: str, how: str, release: str | None, now: float) -> bool:
        """The unlock is accepted: the account has Quickened now, from this world (unless it had it already). True if
        this gave it."""
        with self.connection() as conn, conn.transaction():
            conn.execute("UPDATE central.unlocks SET accepted_at = %s, how = %s, release = %s, note = '', checked_at = %s "
                         'WHERE world_id = %s AND account_id = %s AND accepted_at IS NULL AND revoked_at IS NULL',
                         (ts(now), how, release, ts(now), world_id, account_id))
            return conn.execute('UPDATE central.accounts SET quickened_at = %s, quickened_world = %s '
                                'WHERE id = %s AND quickened_at IS NULL', (ts(now), world_id, account_id)).rowcount == 1

    def note_unlock(self, world_id: str, account_id: str, note: str, now: float) -> None:
        with self.connection() as conn:
            conn.execute('UPDATE central.unlocks SET note = %s, checked_at = %s WHERE world_id = %s AND account_id = %s',
                         (note, ts(now), world_id, account_id))

    def unlocks_claimed(self, world_id: str, since: float) -> int:
        """How many accounts this world first claimed an unlock for since then."""
        with self.connection() as conn:
            return conn.execute('SELECT count(*) FROM central.unlocks WHERE world_id = %s AND first_claimed_at >= %s',
                                (world_id, ts(since))).fetchone()[0]

    def flag_unlocks(self, world_id: str, since: float, reason: str, now: float) -> int:
        """Marks for review the world's unlocks accepted since then (not already flagged or revoked); they stay in
        force until an admin revokes them. How many."""
        with self.connection() as conn:
            return conn.execute('UPDATE central.unlocks SET flagged_at = %s, flag_reason = %s WHERE world_id = %s AND '
                                'accepted_at >= %s AND flagged_at IS NULL AND revoked_at IS NULL',
                                (ts(now), reason, world_id, ts(since))).rowcount

    def unlocks(self, world_id: str | None = None, flagged: bool = False, account_id: str | None = None) -> list[dict]:
        where, params = [], []
        if world_id:
            where.append('u.world_id = %s')
            params.append(world_id)
        if account_id:
            where.append('u.account_id = %s')
            params.append(account_id)
        if flagged:
            where.append('u.flagged_at IS NOT NULL AND u.revoked_at IS NULL')
        columns = ', '.join(f'u.{c}' for c in self.UNLOCK.split(', '))
        with self.connection() as conn:
            return [self._unlock(r, ('username',)) for r in conn.execute(
                f'SELECT {columns}, a.username FROM central.unlocks u JOIN central.accounts a ON a.id = u.account_id '
                f'{"WHERE " + " AND ".join(where) if where else ""} ORDER BY u.first_claimed_at, u.account_id',
                params).fetchall()]

    def clear_unlock_flag(self, world_id: str, account_id: str) -> bool:
        with self.connection() as conn:
            return conn.execute("UPDATE central.unlocks SET flagged_at = NULL, flag_reason = '' WHERE world_id = %s AND "
                                'account_id = %s AND flagged_at IS NOT NULL', (world_id, account_id)).rowcount == 1

    def revoke_unlock(self, world_id: str, account_id: str, note: str, now: float) -> bool:
        """An admin takes the unlock back (kept, marked revoked). If the account's Quickened came from it, the account
        keeps Quickened only from another accepted unlock still standing (the earliest), else loses it. Its Quickened
        wolves already made stay as they are (a wolf's tier never changes). False if there was none to revoke."""
        with self.connection() as conn, conn.transaction():
            if conn.execute('UPDATE central.unlocks SET revoked_at = %s, revoked_note = %s WHERE world_id = %s AND '
                            'account_id = %s AND revoked_at IS NULL', (ts(now), note, world_id, account_id)).rowcount != 1:
                return False
            row = conn.execute('SELECT quickened_world FROM central.accounts WHERE id = %s FOR UPDATE',
                               (account_id,)).fetchone()
            if row and row[0] == world_id:
                other = conn.execute('SELECT world_id, accepted_at FROM central.unlocks WHERE account_id = %s AND '
                                     'accepted_at IS NOT NULL AND revoked_at IS NULL ORDER BY accepted_at LIMIT 1',
                                     (account_id,)).fetchone()
                conn.execute('UPDATE central.accounts SET quickened_at = %s, quickened_world = %s WHERE id = %s',
                             (other[1] if other else None, other[0] if other else None, account_id))
            return True

    def announce_quickened(self, account_id: str, now: float) -> bool:
        """The account's Quickened announcement has been shown (doc 49, 9.1: the client's fanfare, once per account):
        marked now unless it was already. True if this marked it. It may come before central records Quickened itself
        (the world's banner shows at once; its heartbeat brings the unlock here within a minute or so)."""
        with self.connection() as conn:
            return conn.execute('UPDATE central.accounts SET quickened_announced_at = %s '
                                'WHERE id = %s AND quickened_announced_at IS NULL', (ts(now), account_id)).rowcount == 1

    def ticketed_wolves(self, world_id: str, wolves: list[str], since: float) -> set[str]:
        """Which of these wolves count as online at this world (the honest count): its latest ticket from central, to
        any world, was for this one and since then; and the wolf still exists, on an account that isn't banned. (A
        past visitor now on another world, a deleted wolf or a banned account's wolf doesn't count.)"""
        if not wolves:
            return set()
        with self.connection() as conn:
            return {r[0] for r in conn.execute(
                'SELECT t.wolf_id FROM (SELECT DISTINCT ON (wolf_id) wolf_id, world_id FROM central.tickets '
                '                       WHERE wolf_id = ANY(%s) AND issued_at >= %s '
                '                       ORDER BY wolf_id, issued_at DESC, jti DESC) t '
                'JOIN central.wolves w ON w.id = t.wolf_id JOIN central.accounts a ON a.id = w.account_id '
                'WHERE t.world_id = %s AND NOT a.banned',
                (list(wolves), ts(since), world_id)).fetchall()}

    def record_ticket(self, jti: str, world_id: str, wolf_id: str, account_id: str, kid: str, now: float,
                      expires: float) -> None:
        with self.connection() as conn:
            conn.execute('INSERT INTO central.tickets (jti, world_id, wolf_id, account_id, kid, issued_at, expires_at) '
                         'VALUES (%s,%s,%s,%s,%s,%s,%s)', (jti, world_id, wolf_id, account_id, kid, ts(now), ts(expires)))

    def tickets_issued(self, world_id: str, since: float) -> int:
        with self.connection() as conn:
            return conn.execute('SELECT count(*) FROM central.tickets WHERE world_id = %s AND issued_at >= %s',
                                (world_id, ts(since))).fetchone()[0]

    # ---------------------------------------------------------------- Housekeeping

    def prune(self, now: float, tickets_kept: float = 30 * 86400, stars_kept: float = 365 * 86400) -> dict:
        with self.connection() as conn, conn.transaction():
            return {
                'sessions': conn.execute('DELETE FROM central.sessions WHERE refresh_expires <= %s',
                                         (ts(now),)).rowcount,
                'spent': conn.execute('DELETE FROM central.spent_refresh WHERE expires_at <= %s', (ts(now),)).rowcount,
                'reserved': conn.execute('DELETE FROM central.reserved_names WHERE until <= %s', (ts(now),)).rowcount,
                'tickets': conn.execute('DELETE FROM central.tickets WHERE issued_at <= %s',
                                        (ts(now - tickets_kept),)).rowcount,
                # (Stars are evidence for an unlock that may take months: kept a year.)
                'star claims': conn.execute('DELETE FROM central.star_claims WHERE heard_at <= %s',
                                            (ts(now - stars_kept),)).rowcount,
                'star confirmations': conn.execute('DELETE FROM central.star_confirmations WHERE at <= %s',
                                                   (ts(now - stars_kept),)).rowcount,
            }
