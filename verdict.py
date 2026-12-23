"""Score the GPU link before and after VFIO release."""


def evaluate(samples, events, start, end):
    if len(events) != 1 or abs(events[0] - end) > 15:
        return "INCONCLUSIVE", "expected one VFIO reset at release"
    reset = events[0]
    if not samples or samples[0][0] > start:
        return "INCONCLUSIVE", "short trace"
    if any(
        b[0] <= a[0] or b[0] - a[0] > 2.5
        for a, b in zip(samples, samples[1:])
        if b[0] >= start
    ):
        return "INCONCLUSIVE", "sampling gap"
    baseline = [v for t, v in samples if start - 3 <= t < reset - 2]
    if not baseline or set(baseline) != {"64.0 GT/s PCIe x16"}:
        return "INCONCLUSIVE", "unhealthy baseline"
    if samples[-1][0] < reset + 65:
        return "INCONCLUSIVE", "need 65 seconds of post-release samples"
    final = [v for t, v in samples if t >= samples[-1][0] - 30]
    if len(final) >= 12 and set(final) == {"2.5 GT/s PCIe x16"}:
        return "RED", "Gen6 x16 to Gen1 x16 throughout the final 30 seconds"
    if all(v == "64.0 GT/s PCIe x16" for t, v in samples if t >= reset + 5):
        return "GREEN", "Gen6 x16 after VFIO release"
    return "INCONCLUSIVE", "mixed speeds or widths"
