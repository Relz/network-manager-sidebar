"""Explicit collection target for every specification, including unbound steps."""

import pytest
from pytest_bdd import scenarios

from .support.cases import checked_features


def validate_categories():
    categories = {"critical", "integration", "ui"}
    for feature in checked_features():
        if categories & feature.tags:
            raise pytest.UsageError(f"{feature.filename}: category on feature")
        for scenario in feature.scenarios.values():
            location = f"{feature.filename}:{scenario.line_number}"
            if len(categories & scenario.tags) != 1:
                raise pytest.UsageError(f"{location}: expected exactly one category")
            if any(categories & table.tags for table in scenario.examples):
                raise pytest.UsageError(f"{location}: category on Examples")


validate_categories()
scenarios(".")
