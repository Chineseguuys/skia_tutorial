#!/usr/bin/env python3
"""按 Skia 的 DEPS 文件同步 third_party 依赖到锁定的 commit。

背景：Skia 主仓库用 DEPS 文件把每个第三方库钉在某个 commit 上。如果只做了
`git pull` 更新 Skia 本身，而没有同步这些依赖，就会出现
"xxx.cc missing and no known rule to make it" 这类 ninja 报错——因为
Skia 的 BUILD.gn 是新版（引用了新文件），而依赖源码还是旧版。

本脚本替代官方 `gclient sync`，不引入 depot_tools：解析 DEPS，对每个条目
fetch 并 checkout 到锁定 commit（detached HEAD，与 gclient 的行为一致）。

用法示例：
    # 看看会改什么，不动磁盘
    python3 sync_skia_deps.py --dry-run

    # 同步全部（默认跳过本地有未提交改动的仓库）
    python3 sync_skia_deps.py

    # 只同步 harfbuzz，8 路并行
    python3 sync_skia_deps.py --only harfbuzz --jobs 8

    # 连同缺失的目录一起 clone（v8/emsdk 很大，默认不 clone）
    python3 sync_skia_deps.py --clone-missing

注意：本脚本不会初始化依赖仓库自带的 git 子模块（LLVM、VK-GL-CTS 等），
因为 Skia 的 DEPS 不管理它们，`ninja skia` 也用不到。
"""

from __future__ import annotations

import argparse
import os
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor, as_completed
from dataclasses import dataclass

DEFAULT_SKIA_ROOT = "/home/yanjiangha/mirrors/sda1_doc/temp_storage/skia"

# DEPS 里的条目形如：
#   "third_party/externals/harfbuzz" : "https://.../harfbuzz.git@9cb1fee5...",
DEP_RE = re.compile(
    r'^\s*"(?P<path>[^"]+)"\s*:\s*"(?P<url>[^"]+?)@(?P<sha>[0-9a-f]{7,40})"',
    re.M,
)

# 结果状态
OK = "up-to-date"
FETCHED = "updated"
SKIPPED = "skipped"
FAILED = "failed"
MISSING = "missing"


@dataclass
class Dep:
    path: str
    url: str
    sha: str


@dataclass
class Result:
    path: str
    status: str
    detail: str = ""


def parse_deps(skia_root: str) -> list[Dep]:
    deps_file = os.path.join(skia_root, "DEPS")
    if not os.path.isfile(deps_file):
        sys.exit(f"找不到 DEPS 文件：{deps_file}")
    with open(deps_file, encoding="utf-8") as f:
        text = f.read()
    return [
        Dep(m.group("path"), m.group("url"), m.group("sha"))
        for m in DEP_RE.finditer(text)
    ]


def git(cwd: str, *args: str, timeout: int | None = None) -> subprocess.CompletedProcess:
    return subprocess.run(
        ["git", "-C", cwd, *args],
        capture_output=True,
        text=True,
        timeout=timeout,
    )


def has_commit(repo: str, sha: str) -> bool:
    return git(repo, "cat-file", "-e", f"{sha}^{{commit}}").returncode == 0


def to_commit(repo: str, sha: str) -> str:
    """把 DEPS 里的 SHA 解析成真正的 commit SHA。

    DEPS 有时钉的是一个 annotated tag 对象的 SHA（例如 perfetto 钉在 tag v26.1
    的对象上），而 HEAD 指向的是该 tag 背后的 commit。两者字符串不相等但语义相同，
    直接比较会误判为"未同步"。
    """
    proc = git(repo, "rev-parse", "--verify", "--quiet", f"{sha}^{{commit}}")
    return proc.stdout.strip() or sha


def head_of(repo: str) -> str:
    return git(repo, "rev-parse", "HEAD").stdout.strip()


def sync_one(dep: Dep, skia_root: str, dry_run: bool, clone_missing: bool,
             force: bool) -> Result:
    """把单个依赖切到 DEPS 锁定的 commit。

    注意：这里刻意不做 `git submodule update`。Skia 的 DEPS 不管理依赖自身的
    子模块，官方 gclient sync 也不会去拉它们。angle2/swiftshader/dawn 这些仓库
    的子模块包含完整 LLVM、VK-GL-CTS 等，递归拉取会多出几十 GB 且对
    `ninja skia` 毫无用处。
    """
    repo = os.path.join(skia_root, dep.path)

    # 目录不存在：默认只报告，避免意外拉下 v8/emsdk 这类大仓库
    if not os.path.isdir(repo):
        if not clone_missing:
            return Result(dep.path, MISSING,
                          "目录不存在（用 --clone-missing 才会 clone）")
        if dry_run:
            return Result(dep.path, FETCHED, f"[dry-run] clone {dep.url}@{dep.sha[:10]}")
        proc = subprocess.run(
            ["git", "clone", "--origin", "origin", dep.url, repo],
            capture_output=True, text=True,
        )
        if proc.returncode != 0:
            return Result(dep.path, FAILED, f"clone 失败：{proc.stderr.strip()[-300:]}")
        return Result(dep.path, FETCHED, "已 clone")

    if not os.path.isdir(os.path.join(repo, ".git")):
        return Result(dep.path, FAILED, "目录存在但不是 git 仓库")

    current = head_of(repo)
    if current == dep.sha:
        return Result(dep.path, OK, current[:10])

    # 保护本地改动：默认不覆盖，避免抹掉用户手工打过的补丁
    dirty = git(repo, "status", "--porcelain").stdout.strip()
    if dirty and not force:
        n = len(dirty.splitlines())
        return Result(dep.path, SKIPPED, f"有 {n} 处未提交改动（--force 可强制覆盖）")

    steps: list[str] = []

    if not has_commit(repo, dep.sha):
        if dry_run:
            steps.append(f"[dry-run] fetch {dep.sha[:10]}")
        else:
            # googlesource 允许按 SHA 直接 fetch；不支持的镜像回退到全量 fetch
            proc = git(repo, "fetch", "origin", dep.sha, timeout=1800)
            if proc.returncode != 0:
                proc = git(repo, "fetch", "origin", timeout=3600)
                if proc.returncode != 0:
                    return Result(dep.path, FAILED,
                                  f"fetch 失败：{proc.stderr.strip()[-300:]}")
                steps.append("fetch(全量回退)")
            else:
                steps.append(f"fetch {dep.sha[:10]}")
            if not has_commit(repo, dep.sha):
                return Result(dep.path, FAILED, "fetch 后仍找不到目标 commit")

    # 钉在 tag 上时，HEAD 已经等于 tag 背后的 commit，无需再 checkout
    target = to_commit(repo, dep.sha)
    if current == target:
        return Result(dep.path, OK, f"{current[:10]} (tag {dep.sha[:10]})")

    if dry_run:
        steps.append(f"[dry-run] checkout {dep.sha[:10]}")
    else:
        proc = git(repo, "checkout", dep.sha)
        if proc.returncode != 0:
            return Result(dep.path, FAILED, f"checkout 失败：{proc.stderr.strip()[-300:]}")
        steps.append(f"checkout {dep.sha[:10]}")

    return Result(dep.path, FETCHED, "; ".join(steps))


def contains(path: str, patterns: list[str]) -> bool:
    """path 是否命中任一片段；patterns 为空时恒为 False，便于 --skip 直接取反使用。"""
    return any(p in path for p in patterns)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--skia-root", default=DEFAULT_SKIA_ROOT,
                    help=f"Skia 仓库根目录（默认 {DEFAULT_SKIA_ROOT}）")
    ap.add_argument("--jobs", type=int, default=4, help="并行任务数（默认 4）")
    ap.add_argument("--dry-run", action="store_true", help="只打印计划，不修改磁盘")
    ap.add_argument("--only", action="append", default=[],
                    help="只处理路径包含该片段的条目，可重复")
    ap.add_argument("--skip", action="append", default=[],
                    help="跳过路径包含该片段的条目，可重复")
    ap.add_argument("--clone-missing", action="store_true",
                    help="目录不存在时执行 clone（v8/emsdk 体积很大，默认不 clone）")
    ap.add_argument("--force", action="store_true",
                    help="即使有未提交改动也强制 checkout")
    args = ap.parse_args()

    skia_root = os.path.abspath(args.skia_root)
    deps = parse_deps(skia_root)
    selected = [d for d in deps
                if (not args.only or contains(d.path, args.only))
                and not contains(d.path, args.skip)]

    if not selected:
        sys.exit("没有匹配的 DEPS 条目")

    print(f"Skia 仓库：{skia_root}")
    print(f"DEPS 条目共 {len(deps)} 个，本次处理 {len(selected)} 个，"
          f"并行度 {args.jobs}" + ("（dry-run）" if args.dry_run else ""))
    print("-" * 72)

    results: list[Result] = []
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        # 用 as_completed 流式输出：某个大仓库 fetch 慢时不会挡住其他仓库的日志
        futures = {pool.submit(sync_one, d, skia_root, args.dry_run,
                               args.clone_missing, args.force): d
                   for d in selected}
        for fut in as_completed(futures):
            d = futures[fut]
            try:
                r = fut.result()
            except subprocess.TimeoutExpired:
                r = Result(d.path, FAILED, "超时")
            except Exception as exc:  # noqa: BLE001 - 单个仓库失败不应中断整体
                r = Result(d.path, FAILED, f"{type(exc).__name__}: {exc}")
            results.append(r)
            print(f"  [{r.status:9s}] {r.path}" + (f"  <- {r.detail}" if r.detail else ""))
            sys.stdout.flush()

    # 汇总按 DEPS 中的原始顺序排列，便于和 DEPS 文件对照
    order = {d.path: i for i, d in enumerate(selected)}
    results.sort(key=lambda r: order.get(r.path, 0))
    print("-" * 72)
    counts = {s: sum(1 for r in results if r.status == s)
              for s in (OK, FETCHED, SKIPPED, MISSING, FAILED)}
    print(f"已是最新 {counts[OK]}，已更新 {counts[FETCHED]}，跳过 {counts[SKIPPED]}，"
          f"缺失 {counts[MISSING]}，失败 {counts[FAILED]}")

    if counts[MISSING]:
        print("\n以下条目目录不存在，若构建需要它们请加 --clone-missing 重跑：")
        for r in results:
            if r.status == MISSING:
                print(f"  {r.path}")
    if counts[FAILED]:
        print("\n以下条目处理失败：")
        for r in results:
            if r.status == FAILED:
                print(f"  {r.path}: {r.detail}")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())