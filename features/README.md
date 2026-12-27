# Behavior specifications

Keep scenarios focused on the main sidebar flows and their safety guarantees.

The `@critical` scenarios define the application's acceptance criteria. They
describe what users can do, how the sidebar reflects network state, and which
connections and profiles must be preserved.

Give each scenario or outline exactly one category:

- `@critical` — user-visible outcomes and safety guarantees that should survive
  routine UI and implementation changes.
- `@integration` — interactions with NetworkManager, the profile editor, or the
  AmneziaWG service, including request counts, timing, and backend failure codes.
- `@ui` — presentation choices such as specific wording, tooltips, and which
  controls are visible.

Keep category tags off features so that scenarios can be selected independently.
Use Python identifiers for tag names and register them in [pytest.ini](../pytest.ini).
Give related checks the same identifier, such as `@CP_01` or `@AWG_03`.

Each `.feature` file has a matching `test_*.py` module in
[tests/functional/](../tests/functional/). See [Running functional tests](../tests/functional/RUNNING.md)
to validate the specifications or run the scenarios.
