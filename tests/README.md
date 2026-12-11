# Host-Side Automated Unit Tests

Automated C++, Python, and JavaScript test suites verifying core firmware logic and PWA transport behavior on a desktop machine using hardware fakes (no ESP32 required).

| Suite | Contents | What It Tests |
|---|---|---|
| [`buzzer-and-integration/`](buzzer-and-integration/) | `test_buzzer.cpp`, `run_tests.py`, `fakes/` (`Arduino.h`, `Preferences.h`, `TinyGPSPlus.h`), `results.txt` | Buzzer state machine (Discreet, Siren, Silent modes), protocol framing, and integration regression checks |
| [`communications/`](communications/) | `communications_test.cpp`, `transport_test.js`, `run_tests.py`, `fakes/` | ESP-NOW packet integrity, SMS queue & GPS follow-up logic, and PWA `transport.js` parsing |

## Running Tests

From either test folder (requires Python 3, `g++`, and Node.js for JS tests):

```bash
python run_tests.py
```
