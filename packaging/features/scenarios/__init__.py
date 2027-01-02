"""One module for each area of the README's feature list, in the order they run."""
from . import (agent, appearance, attachments, clipboard, island, music, permissions, providers, resting, search,
               settings, shelf, system, timer)

ALL = [island, resting, appearance, music, agent, providers, permissions, attachments, search, timer, shelf,
       clipboard, settings, system]
