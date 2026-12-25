"""Print the commit list for a release at HEAD, ready for GitHub Markdown."""

import html
import re
import subprocess
import sys


def git(*args):
    return subprocess.check_output(["git", *args]).decode("utf-8", errors="replace")


def version(tag):
    return tuple(map(int, tag[1:].split(".")))


def previous_tag(current):
    # Ignore prereleases, unrelated branches and any later tags on the same commit.
    target = version(current)
    tags = git("tag", "--merged", "HEAD", "--list", "v*").splitlines()
    stable = re.compile(r"v(0|[1-9][0-9]*)(\.(0|[1-9][0-9]*)){2}")
    earlier = (tag for tag in tags if stable.fullmatch(tag) and version(tag) < target)
    return max(earlier, key=version, default=None)


def notes(current, url):
    previous = previous_tag(current)
    span = f"refs/tags/{previous}..HEAD" if previous else "HEAD"
    log = git("log", "--reverse", "--topo-order", "-z", "--format=%H%x09%s", span, "--")
    commits = log.rstrip("\0").split("\0") if log else []
    count = len(commits)
    since = f" since {previous}" if previous else ""
    print("<details>")
    print(f"<summary>{count} {'commit' if count == 1 else 'commits'}{since}</summary>\n")
    for row in commits:
        sha, subject = row.split("\t", 1)
        # A commit title is plain text, even if it contains Markdown or HTML.
        text = re.sub(r"([\\`*_\[\]~])", r"\\\1", html.escape(subject, quote=False))
        text = text.replace("@", "&#64;")
        print(f"- {text} ([`{sha[:7]}`]({url}/commit/{sha}))")
    print("\n</details>")
    if previous:
        print(f"\n[Compare {previous} and {current}]({url}/compare/{previous}...{current})")


if __name__ == "__main__":
    notes(*sys.argv[1:])
