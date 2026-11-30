#!/bin/sh
# Record only lifecycle metadata, never prompts or tool arguments.
umask 077
jq -c '{event: .hook_event_name, session_id: .session_id, turn_id: .turn_id, observed_at: (now | todateiso8601)}' >> "$(dirname "$0")/hook-probe.jsonl"
