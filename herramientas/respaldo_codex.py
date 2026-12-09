"""Update the project's single Codex JSONL backup and its project-memory record."""

import json
import os
import sys
from datetime import datetime
from pathlib import Path
from tempfile import NamedTemporaryFile


def read_sessions(path):
    sessions = {}
    if not path.exists():
        return sessions
    with path.open(encoding="utf-8-sig") as source:
        for line in source:
            if not line.strip():
                continue
            if not line.endswith("\n"):
                break  # Codex may be writing the last record as we read.
            record = json.loads(line)
            if record["type"] == "memoria_proyecto":
                continue
            if record["type"] == "session_meta":
                entries = sessions.setdefault(record["payload"]["id"], [])
            entries.append(line)
    return sessions


def update_backup(chat, backup, project):
    sessions = read_sessions(backup)
    current = read_sessions(chat)
    if len(current) != 1:
        raise ValueError(f"No se pudo identificar la sesión en {chat}")
    for session_id, entries in current.items():
        if len(entries) >= len(sessions.get(session_id, [])):
            sessions[session_id] = entries

    sources = [project.parent / "AGENTS.md", project / "PENDIENTES.md", project / "RESUMEN.md"]
    sources = [path for path in sources if path.exists()]
    sources.extend(sorted((backup.parent / "memoria").glob("*.md")))
    memory = {
        "type": "memoria_proyecto",
        "timestamp": datetime.now().astimezone().isoformat(timespec="seconds"),
        "payload": {
            path.name: path.read_text(encoding="utf-8-sig") for path in sources
        },
    }
    with NamedTemporaryFile(
        mode="w", encoding="utf-8", newline="\n", dir=backup.parent, delete=False
    ) as output:
        temporary = Path(output.name)
        try:
            for entries in sessions.values():
                output.writelines(entries)
            output.write(json.dumps(memory, ensure_ascii=False) + "\n")
            output.close()
            os.replace(temporary, backup)
        finally:
            output.close()
            temporary.unlink(missing_ok=True)
    print(f"Respaldo actualizado: {backup} ({len(sessions)} conversaciones)")


if __name__ == "__main__":
    update_backup(*(Path(argument) for argument in sys.argv[1:]))
