#!/usr/bin/env python3
"""
GitHub 릴리스를 web/firmware/ 로 내려받는다 — 펌웨어 탭이 읽는 것.

★ 왜 복사해 두나

  릴리스 첨부 파일은 CORS 를 안 열어 줘서 브라우저가 직접 못 읽는다.
  목록 API 는 열려 있지만 시간당 60번 제한이 있다. Pages 를 배포할 때
  같은 자리에 넣어 두면 둘 다 신경 쓸 일이 없다.

★ 생성물이라 커밋하지 않는다 (.gitignore). 배포 때 Actions 가 만든다.
  로컬에서 펌웨어 탭을 띄워 보려면 한 번 돌린다.

사용법
    python3 web/tools/gen_releases.py
"""

import hashlib
import json
import os
import re
import shutil
import sys
import urllib.request
from pathlib import Path

REPO  = os.environ.get("GITHUB_REPOSITORY", "chcbaram/qmk-link")
OUT   = Path(__file__).resolve().parent.parent / "firmware"
TREES = ("via", "vial")


def get(url, accept):
    headers = {"Accept": accept, "User-Agent": "gen-releases"}
    if os.environ.get("GITHUB_TOKEN") and url.startswith("https://api.github.com/"):
        headers["Authorization"] = "Bearer " + os.environ["GITHUB_TOKEN"]
    with urllib.request.urlopen(urllib.request.Request(url, headers=headers), timeout=60) as r:
        return r.read()


def payload(uf2):
    """UF2 블록의 알맹이만 이어 붙인다. 글자가 블록 경계에 걸쳐도 찾을 수 있게."""
    return b"".join(uf2[o + 32:o + 32 + int.from_bytes(uf2[o + 16:o + 20], "little")]
                    for o in range(0, len(uf2), 512))


def main():
    rels = json.loads(get(f"https://api.github.com/repos/{REPO}/releases?per_page=100",
                          "application/vnd.github+json"))
    shutil.rmtree(OUT, ignore_errors=True)
    OUT.mkdir()
    out = []

    for rel in rels:
        if rel["draft"] or rel["prerelease"]:
            continue

        tag = rel["tag_name"]
        if not re.fullmatch(r"v\d+\.\d+\.\d+", tag):
            continue

        files, fw = {}, ""
        for tree in TREES:
            name  = f"qmk-link-{tree}.uf2"
            asset = next((a for a in rel["assets"] if a["name"] == name), None)
            if asset is None:
                continue

            data   = get(asset["browser_download_url"], "application/octet-stream")
            sha    = hashlib.sha256(data).hexdigest()
            digest = asset.get("digest") or ""
            if digest and digest != "sha256:" + sha:
                sys.exit(f"{tag} {name} : 받은 파일의 해시가 다르다")

            (OUT / tag).mkdir(exist_ok=True)
            (OUT / tag / name).write_bytes(data)
            files[tree] = {"path": f"firmware/{tag}/{name}", "size": len(data), "sha256": sha}

            # 보드가 말하는 버전 문자열. 지금 어느 릴리스가 올라가 있는지 맞춰 본다.
            m  = re.search(rb"V\d{6}R\d+", payload(data))
            fw = m.group().decode() if m else fw

        if not files:
            continue
        out.append({"tag": tag, "date": rel["published_at"][:10], "fw": fw,
                    "url": rel["html_url"], "notes": rel["body"] or "", "files": files})
        print(f"{tag}  {rel['published_at'][:10]}  {fw}  {', '.join(files)}")

    out.sort(key=lambda r: [int(x) for x in r["tag"][1:].split(".")], reverse=True)
    if not out:
        sys.exit("릴리스를 하나도 못 받았다")
    (OUT / "releases.json").write_text(json.dumps(out, ensure_ascii=False, indent=1))


if __name__ == "__main__":
    main()
