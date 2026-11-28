#!/usr/bin/env python3
"""Shared plotting utilities for the standalone experiment artifact."""

from __future__ import annotations

import math
import statistics


# Two-sided 95% Student-t critical values for df=1,...,30.  The headline
# protocol uses ten repetitions (df=9).
T_CRITICAL_975 = (
    math.nan, 12.706, 4.303, 3.182, 2.776, 2.571, 2.447, 2.365,
    2.306, 2.262, 2.228, 2.201, 2.179, 2.160, 2.145, 2.131,
    2.120, 2.110, 2.101, 2.093, 2.086, 2.080, 2.074, 2.069,
    2.064, 2.060, 2.056, 2.052, 2.048, 2.045, 2.042,
)


def mean_interval(values: list[float]) -> tuple[float, float, float, float]:
    """Return mean, lower CI, upper CI, and sample standard deviation."""

    if not values:
        raise ValueError("cannot summarize an empty sample")
    center = statistics.fmean(values)
    if len(values) <= 1:
        return center, center, center, 0.0
    deviation = statistics.stdev(values)
    degrees_of_freedom = len(values) - 1
    critical = (
        T_CRITICAL_975[degrees_of_freedom]
        if degrees_of_freedom < len(T_CRITICAL_975)
        else 1.960
    )
    half_width = critical * deviation / math.sqrt(len(values))
    return center, center - half_width, center + half_width, deviation
