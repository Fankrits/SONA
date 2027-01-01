"""Waiting for the app to catch up."""
import time


def until(condition, timeout=8.0, step=0.1):
    """Polls `condition` until it is truthy or `timeout` seconds have passed, and returns its value."""
    end = time.monotonic() + timeout
    while True:
        value = condition()
        if value or time.monotonic() >= end:
            return value
        time.sleep(step)


def settle(seconds=0.5):
    """Gives an animation or a background task time to finish, where nothing can be polled."""
    time.sleep(seconds)


def replace(source, target):
    """Moves `source` onto `target`, waiting while Windows lets a reader of `target` hold it."""
    for _ in range(100):
        try:
            source.replace(target)
            return
        except PermissionError:
            time.sleep(0.02)
    source.replace(target)
