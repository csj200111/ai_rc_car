"""Task rewards only; no changes to sensing, actions, or termination rules."""
PROFILES = ("world_x_progress_v1", "potential_v2", "navigation_v3", "clearance_v4")


def task_reward(profile, start_x, end_x, terminated, reason, interval_ms, gamma):
    if profile == "world_x_progress_v1":
        return 10 * (end_x - start_x) - 0.01 + (
            (5.0 if reason == "goal" else -2.0) if terminated else 0.0)
    if profile not in ("potential_v2", "navigation_v3", "clearance_v4"):
        raise ValueError("Unknown reward profile")
    # True terminal states have zero potential, including failure. Thus a
    # failed partial drive cannot retain its accumulated progress bonus.
    # Time-limit truncations remain nonterminal for SB3's value bootstrap.
    potential_next = 0.0 if terminated else 10 * end_x
    base = -0.1 * interval_ms / 1000
    if terminated:
        base += 10.0 if reason == "goal" else -5.0
    return base + gamma * potential_next - 10 * start_x
