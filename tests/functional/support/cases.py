"""Validate feature files and check full-suite execution against their examples."""

from collections import Counter

import pytest
from pytest_bdd.feature import get_features
from pytest_bdd.gherkin_parser import get_gherkin_document
from pytest_bdd.scenario import get_features_base_dir


def source_scenarios(children):
    for child in children:
        if child.scenario:
            yield child.scenario
        elif child.rule:
            yield from source_scenarios(child.rule.children)


def checked_features():
    for feature in get_features([get_features_base_dir(__file__)]):
        # pytest-bdd indexes scenarios by name across the entire feature,
        # including Rules. Only the original document retains both definitions.
        document = get_gherkin_document(feature.filename)
        lines = {}
        for scenario in source_scenarios(document.feature.children):
            if scenario.name in lines:
                raise pytest.UsageError(
                    f"{feature.filename}:{scenario.location.line}: duplicate scenario "
                    f"{scenario.name!r} (first defined on line {lines[scenario.name]})"
                )
            lines[scenario.name] = scenario.location.line
        yield feature


def case_key(scenario):
    location = f"{scenario.feature.filename}:{scenario.line_number}"
    return location, scenario.name, tuple(step.name for step in scenario.steps)


class ScenarioCoverage:
    def __init__(self):
        # Include features without a test module and count rendered outline rows.
        self.remaining = Counter()
        self.running = {}
        self.errors = []
        for feature in checked_features():
            for scenario in feature.scenarios.values():
                examples = [row for table in scenario.examples for row in table.as_contexts()]
                for row in examples or [{}]:
                    self.remaining[case_key(scenario.render(row))] += 1

    def pytest_bdd_before_scenario(self, request, scenario):
        key = case_key(scenario)
        if self.remaining[key] <= 0:
            pytest.fail(f"Unexpected or duplicate Gherkin case: {key}")
        self.running[request.node.nodeid] = key

    def pytest_runtest_logreport(self, report):
        # A setup skip never reaches the scenario hook. A step can skip after it.
        if report.skipped:
            self.errors.append(f"Skipped test: {report.nodeid}")
        if report.when == "call" and report.passed:
            key = self.running.pop(report.nodeid, None)
            if key is not None:
                self.remaining[key] -= 1

    def pytest_sessionfinish(self, session, exitstatus):
        if exitstatus or session.config.option.collectonly:
            return
        if not self.errors:
            for path, name, _ in self.remaining.elements():
                self.errors.append(f"Unexecuted Gherkin case: {path}: {name}")
        if self.errors:
            session.exitstatus = pytest.ExitCode.TESTS_FAILED

    def pytest_terminal_summary(self, terminalreporter):
        if self.errors:
            terminalreporter.section("Incomplete Gherkin coverage", red=True)
            for error in self.errors:
                terminalreporter.line(error)
