import json
import tempfile
import unittest
from pathlib import Path

from bridge import approval_observed


class ApprovalTest(unittest.TestCase):
    def test_concurrent_turns_and_completion(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "events"
            self.assertIsNone(approval_observed(path))
            def write(event, session, turn):
                with path.open("a") as stream:
                    stream.write(json.dumps({"event": event, "session_id": session, "turn_id": turn}) + "\n")
            write("PermissionRequest", "a", "1")
            write("PostToolUse", "a", "1")
            self.assertTrue(approval_observed(path))
            write("PermissionRequest", "b", "2")
            write("Stop", "a", "1")
            self.assertTrue(approval_observed(path))
            write("Interrupt", "b", "2")
            self.assertFalse(approval_observed(path))


if __name__ == "__main__":
    unittest.main()
