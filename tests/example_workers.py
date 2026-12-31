"""Bounded process workers for independent example verification cases."""
import argparse
from concurrent.futures import ProcessPoolExecutor
import multiprocessing
import os
import shutil
import sys


BUILD_JOBS = None


def configure_build_jobs(jobs):
    global BUILD_JOBS
    BUILD_JOBS = jobs
    if jobs is not None:
        os.environ["CMAKE_BUILD_PARALLEL_LEVEL"] = str(jobs)


def bounded_build_args(args):
    if BUILD_JOBS is not None and tuple(args[:2]) in (("swift", "build"), ("swift", "run")):
        return (*args[:2], "--jobs", str(BUILD_JOBS), *args[2:])
    return args


def verify_with_log(verify, case, work, converter, manifest_only, build_jobs):
    # Isolate both Python and subprocess output per case. This lets the parent
    # replay complete logs in selection order without mixing PASS markers.
    configure_build_jobs(build_jobs)
    sys.stdout.flush()
    sys.stderr.flush()
    with (work / "verification.log").open("wb") as log:
        saved = [os.dup(1), os.dup(2)]
        try:
            os.dup2(log.fileno(), 1)
            os.dup2(log.fileno(), 2)
            sys.stdout.reconfigure(line_buffering=True)
            verify(case, work, converter, manifest_only)
        finally:
            sys.stdout.flush()
            sys.stderr.flush()
            for fd, original in enumerate(saved, start=1):
                os.dup2(original, fd)
                os.close(original)


def verify_selected(verify, cases, converter, manifest_only, workers, build_jobs):
    if workers == 1:
        for case, work in cases:
            verify(case, work, converter, manifest_only)
        return
    # Spawn avoids sharing mutable interpreter state and file descriptors between
    # concurrent cases; both Linux and macOS use the same process model.
    with ProcessPoolExecutor(max_workers=workers, mp_context=multiprocessing.get_context("spawn")) as pool:
        tasks = [pool.submit(verify_with_log, verify, case, work, converter, manifest_only, build_jobs)
                 for case, work in cases]
        try:
            for (_, work), task in zip(cases, tasks):
                try:
                    task.result()
                finally:
                    if (work / "verification.log").exists():
                        with (work / "verification.log").open(encoding="utf-8", errors="replace") as log:
                            shutil.copyfileobj(log, sys.stdout)
                        sys.stdout.flush()
        except BaseException:
            for task in tasks:
                task.cancel()
            raise


def positive_int(value):
    try:
        number = int(value)
    except ValueError as exc:
        raise argparse.ArgumentTypeError("expected a positive integer") from exc
    if number < 1:
        raise argparse.ArgumentTypeError("expected a positive integer")
    return number
