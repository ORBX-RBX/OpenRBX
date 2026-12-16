#!/usr/bin/env python3
"""Server-side Admin CLI for designating the first admin by User ID and managing roles.

Usage:
    python3 admin_cli.py list
    python3 admin_cli.py promote <user_id>
    python3 admin_cli.py demote <user_id>
    python3 admin_cli.py ban <user_id>
    python3 admin_cli.py unban <user_id>
"""

import sys

from database import get_user_by_id, init_db, list_users, set_user_admin, set_user_banned


def main() -> int:
    init_db()
    if len(sys.argv) < 2:
        print(__doc__.strip())
        return 1

    cmd = sys.argv[1].lower()
    if cmd == "list":
        users = list_users()
        if not users:
            print("No users registered.")
            return 0
        print(f"{'ID':<6} {'USERNAME':<22} {'ADMIN':<7} {'BANNED':<7}")
        for u in users:
            print(f"{u['id']:<6} {u['username']:<22} {bool(u['is_admin'])!s:<7} {bool(u['is_banned'])!s:<7}")
        return 0

    if cmd in ("promote", "demote", "ban", "unban"):
        if len(sys.argv) < 3 or not sys.argv[2].isdigit():
            print(f"Usage: python3 admin_cli.py {cmd} <user_id>")
            return 1
        uid = int(sys.argv[2])
        user = get_user_by_id(uid)
        if not user:
            print(f"Error: User ID {uid} not found.")
            return 1
        if cmd == "promote":
            set_user_admin(uid, True)
            print(f"Promoted user #{uid} ({user['username']}) to Admin.")
        elif cmd == "demote":
            set_user_admin(uid, False)
            print(f"Revoked Admin from user #{uid} ({user['username']}).")
        elif cmd == "ban":
            duration_hours = None
            reason = "Violation of rules."
            if len(sys.argv) >= 4:
                dur_arg = sys.argv[3].lower()
                if dur_arg not in ("perm", "permanent", "0"):
                    if dur_arg.isdigit():
                        duration_hours = int(dur_arg)
                    else:
                        reason = " ".join(sys.argv[3:])
                if len(sys.argv) >= 5 and (dur_arg in ("perm", "permanent", "0") or dur_arg.isdigit()):
                    reason = " ".join(sys.argv[4:])
            set_user_banned(uid, True, reason=reason, duration_hours=duration_hours)
            dur_str = f"{duration_hours}h" if duration_hours else "Permanent"
            print(f"Banned user #{uid} ({user['username']}) [{dur_str}]: {reason}")
        elif cmd == "unban":
            set_user_banned(uid, False)
            print(f"Unbanned user #{uid} ({user['username']}).")
        return 0

    print(f"Unknown command: {cmd}")
    print(__doc__.strip())
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
