"""Summarise the R2Revive stats log: per-game and lifetime totals for the local player.

usage: py -3 -I stats_summary.py [path\to\r2revive_stats.jsonl] [--last N]

The log is JSON Lines written by the R2Revive.Stats client mod (see README.md for the event list).
Each game_start opens a game; later lines from the same session (one launch of the client) belong to it.
The Revive launcher moves finished games into one packed file a month beside the log: those are read first. The path of
one of them reads only that month.
"""
import collections
import glob
import gzip
import json
import os
import sys

DEFAULT_LOG = r"C:\Program Files\EA Games\Titanfall2\R2ReviveEA\stats\r2revive_stats.jsonl"
PLAYER_TYPES = ("pilot", "titan")  # victim_type of a player killed on foot / inside their titan
NOT_AI = PLAYER_TYPES + ("auto_titan", "world")  # auto-titans are counted by titan_kill (doomed) events instead
MINE = ("attacker", "pet")  # kills by me, or by my auto-titan
UNCONNECTED = "unconnected"  # GetPlayerName() before the name has synced, which game_start can log as the local name


class Game:
    def __init__(self, start):
        self.start, self.end = start, None
        self.local = None
        self.learn_local(start.get("local") if start else None)
        self.player_kills = self.titan_kills = self.ai_kills = 0
        self.kills_as_pilot = self.kills_as_titan = self.pet_kills = 0
        self.deaths = self.headshots = self.titanfalls = 0
        self.weapons = collections.Counter()
        self.killed_by = collections.Counter()

    def learn_local(self, name):
        """Take the local player's name from the first event that has the real one."""
        if self.local is None and name != UNCONNECTED:
            self.local = name or None

    def add_kill(self, e):
        role, victim_type = e.get("local", ""), e.get("victim_type", "")
        if role in MINE:
            self.learn_local(e.get("attacker"))
            if victim_type in PLAYER_TYPES:
                self.player_kills += 1
            elif victim_type not in NOT_AI:
                self.ai_kills += 1
            else:
                return
            if role == "pet":
                self.pet_kills += 1
            elif e.get("attacker_type") == "titan":
                self.kills_as_titan += 1
            else:
                self.kills_as_pilot += 1
            self.headshots += bool(e.get("headshot"))
            self.weapons[e.get("weapon", "?")] += 1
        elif role == "victim":
            self.learn_local(e.get("victim"))
            self.deaths += 1
            self.killed_by[e.get("attacker") or e.get("attacker_type", "?")] += 1

    def add_titan_kill(self, e):
        if e.get("local") in MINE:
            self.titan_kills += 1

    def board(self):
        """The local player's row from the game_end scoreboard (the server's own count), if any."""
        for row in (self.end or {}).get("scoreboard", []):
            if row.get("name") == self.local:
                return row
        return None

    @property
    def kd(self):
        return self.player_kills / max(self.deaths, 1)


def log_files(path):
    """The log's monthly files, oldest first, then the log itself; or the one monthly file asked for."""
    if path.endswith(".gz"):
        return [path]
    months = sorted(glob.glob(glob.escape(os.path.splitext(path)[0]) + "-[0-9][0-9][0-9][0-9]-[0-9][0-9].jsonl.gz"))
    return months + [path] if os.path.exists(path) or not months else months


def load_games(path):
    games, current = [], {}
    for file in log_files(path):
        opened = gzip.open(file, "rt", encoding="utf-8") if file.endswith(".gz") else open(file, encoding="utf-8")
        with opened as f:
            read_log(f, os.path.basename(file), games, current)
    return games


def read_log(f, name, games, current):
    for n, line in enumerate(f, 1):
        line = line.strip()
        if not line:
            continue
        try:
            e = json.loads(line)
        except json.JSONDecodeError:
            print(f"skipping malformed line {n} of {name}", file=sys.stderr)
            continue
        session, kind = e.get("session"), e.get("event")
        if kind == "game_start":
            current[session] = Game(e)
            games.append(current[session])
            continue
        g = current.get(session)
        if g is None:
            continue
        if kind == "game_end":
            g.end = e
        elif kind == "kill":
            g.add_kill(e)
        elif kind == "titan_kill":
            g.add_titan_kill(e)
        elif kind == "titanfall" and e.get("local", "self") == "self":  # older logs only had the local player's
            g.learn_local(e.get("player"))
            g.titanfalls += 1


def describe(g):
    s, e = g.start, g.end or {}
    result = e.get("result", "unfinished")
    score = f"{e.get('score_us', '?')}-{e.get('score_them', '-')}" if g.end else ""
    row = g.board()
    board = f"  board {row['kills']}/{row['deaths']}/{row['assists']}" if row else ""
    return (
        f"{s['ts'][:16].replace('T', ' ')}  {s.get('map', '?'):<18} {s.get('mode', '?'):<6} {result:<10} {score:<9} "
        f"players {g.player_kills:>3}  titans {g.titan_kills:>2}  ai {g.ai_kills:>3}  deaths {g.deaths:>3}  "
        f"K/D {g.kd:5.2f}  hs {g.headshots:>2}  titanfalls {g.titanfalls}{board}"
    )


def main():
    args = sys.argv[1:]
    last = None
    if "--last" in args:
        i = args.index("--last")
        last = int(args[i + 1])
        del args[i : i + 2]
    games = load_games(args[0] if args else DEFAULT_LOG)
    if last:
        games = games[-last:]
    if not games:
        print("no games logged yet")
        return

    for g in games:
        print(describe(g))

    total = Game(None)
    results = collections.Counter()
    counters = ("player_kills", "titan_kills", "ai_kills", "kills_as_pilot", "kills_as_titan", "pet_kills",
                "deaths", "headshots", "titanfalls")
    for g in games:
        for attr in counters:
            setattr(total, attr, getattr(total, attr) + getattr(g, attr))
        total.weapons += g.weapons
        total.killed_by += g.killed_by
        results[(g.end or {}).get("result", "unfinished")] += 1

    frags = total.player_kills + total.ai_kills
    print()
    print(f"games {len(games)}  ({', '.join(f'{k} {v}' for k, v in results.most_common())})")
    print(
        f"total frags {frags}  vs players {total.player_kills}  vs ai {total.ai_kills}  titans {total.titan_kills}  "
        f"deaths {total.deaths}  K/D vs players {total.kd:.2f}  K/D all {frags / max(total.deaths, 1):.2f}"
    )
    print(
        f"kills as pilot {total.kills_as_pilot}  as titan {total.kills_as_titan}  by auto-titan {total.pet_kills}  "
        f"headshots {total.headshots}  titanfalls {total.titanfalls}"
    )
    print("top weapons: " + ", ".join(f"{w} {c}" for w, c in total.weapons.most_common(5)))
    print("killed most by: " + ", ".join(f"{p} {c}" for p, c in total.killed_by.most_common(3)))


if __name__ == "__main__":
    main()
