"""The results of the checks, printed as they come."""


class Report:
    def __init__(self, on_failure):
        self.on_failure = on_failure  # called with a name for the screenshot of a failed check
        self.area = ""
        self.passed = 0
        self.failed = []
        self.skipped = []

    def section(self, area):
        self.area = area
        print(f"\n== {area}", flush=True)

    def check(self, what, ok, detail=""):
        if ok:
            self.passed += 1
            print(f"  pass  {what}", flush=True)
        else:
            self.failed.append(f"{self.area}: {what}")
            print(f"  FAIL  {what}" + ("" if detail == "" else f"  ({detail})"), flush=True)
            self.on_failure(f"{len(self.failed):02}-{self.area}")
        return bool(ok)

    def skip(self, what, why):
        self.skipped.append(f"{self.area}: {what}")
        print(f"  skip  {what}  ({why})", flush=True)

    def summary(self):
        """Prints the totals and returns the exit code."""
        print(f"\n{self.passed} passed, {len(self.failed)} failed, {len(self.skipped)} skipped")
        for line in self.failed:
            print(f"  FAIL  {line}")
        return 1 if self.failed else 0
