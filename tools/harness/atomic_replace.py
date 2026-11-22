"""os.replace that rides out a Windows reader holding the target; shared by
the store's JSON writes and the self-update's runtime restore."""
import os
import time


def replace_retry(tmp, path):
    for i in range(5):
        try:
            os.replace(tmp, path)
            return
        except PermissionError:
            if i == 4:
                raise
            time.sleep(0.05 * (i + 1))
