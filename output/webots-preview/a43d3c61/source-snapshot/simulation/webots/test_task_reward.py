"""Potential shaping must not pay for partial progress followed by failure."""
import math
from types import SimpleNamespace

from task_reward import task_reward
from search_bootstrap import collect


def run():
    gamma = 0.99
    for terminal_reason, terminal_base in (("blocked", -5), ("goal", 10)):
        expected = sum(gamma ** i * (-0.0224 + (terminal_base if i == 3 else 0)) for i in range(4))
        for path in ((0, 0, 0, 0, 0), (0, 0.2, 0.6, 0.9, 1.2), (0, 0.4, -0.1, 0.7, 0.2)):
            total = sum(gamma ** i * task_reward("potential_v2", path[i], path[i + 1],
                        i == 3, terminal_reason if i == 3 else None, 224, gamma) for i in range(4))
            assert math.isclose(total, expected, abs_tol=1e-12)
        assert (expected > 0) == (terminal_reason == "goal")
    # Truncated states retain their potential for value bootstrap, unlike failures.
    truncated = task_reward("potential_v2", 0.5, 0.5, False, "time_limit", 224, gamma)
    failed = task_reward("potential_v2", 0.5, 0.5, True, "blocked", 224, gamma)
    assert math.isclose(truncated, -0.0724) and math.isclose(failed, -10.0224)
    assert math.isclose(task_reward("potential_v2", 0, 0, False, None, 224, 1),
                        2 * task_reward("potential_v2", 0, 0, False, None, 112, 1))
    try:
        collect(SimpleNamespace(split="evaluation"), None, gamma)
        raise AssertionError("Evaluation data accepted for bootstrap")
    except ValueError:
        pass
    print("Reward contracts passed: terminal telescoping, no failed-progress profit, truncation, time cost, train-only collection.")


if __name__ == "__main__":
    run()
