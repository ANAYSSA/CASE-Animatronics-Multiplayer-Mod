"""Integration regressions for the shipped legacy door and independent station code sources."""
import unittest
from pathlib import Path

SOURCE = (Path(__file__).resolve().parents[1] / 'coop_station.cpp').read_text()


class DoorBindings(unittest.TestCase):
    def test_guest_does_not_issue_a_relative_switch_while_applying_a_snapshot(self):
        apply = SOURCE.split('void CoopStation::apply(', 1)[1].split('applyItems(field(state, "props")', 1)[0]
        door = apply.split('if (item.kind == Kind::door)', 1)[1].split('} else {\n                if (field(o, "position")', 1)[0]
        self.assertNotIn('setBool(s, "get_IsOn", "set_IsOn"', door)
        self.assertNotIn('"ForceClose"', door)

    def test_all_authored_station_codes_are_transmitted(self):
        # RandomClose.Awake makes two independent random draws, one for each label.
        # The monitor is bound to the projector; the control-room door uses the paper.
        self.assertIn('"CodePaper"', SOURCE)
        self.assertIn('"CodeProjector"', SOURCE)
        self.assertIn('"Interactible_Monitor"', SOURCE)
        self.assertIn('stationCodes', SOURCE)

    def test_guest_intent_has_an_explicit_destination_and_revision(self):
        intents = SOURCE.split('CoopStation::json CoopStation::local_intents()', 1)[1].split('void CoopStation::accept(',1)[0]
        self.assertIn('"doorRevision"', intents)
        self.assertIn('"poseTo"', intents)

    def test_stock_interaction_survives_crosshair_reset_on_the_action_frame(self):
        # InteractionManager.CanStart_Interact calls ResetCrosshair(false) and
        # then writes the actual script to m_LastInteractable.
        sample = SOURCE.split('bool CoopStation::sample_interaction()',1)[1].split('CoopStation::json CoopStation::local_intents()',1)[0]
        self.assertIn('"m_LastInteractable"',sample)
        self.assertIn('doorAuthority.canMove',sample)

    def test_mobile_touch_uses_original_raycast_and_does_not_require_a_persistent_crosshair(self):
        self.assertIn('FindInteractable',SOURCE)
        local = SOURCE.split('CoopStation::json CoopStation::local_intents()',1)[1].split('void CoopStation::accept(',1)[0]
        self.assertNotIn('live && t-item.lastHovered<.8 &&',local)


    def test_both_breakers_hold_their_story_callback_until_the_host_acknowledges(self):
        actions=(Path(__file__).resolve().parents[1]/'campaign_actions.cpp').read_text()
        for expected in ('"LinkToElectrobox"','"LinkToElectrobox2"','"OnStateChange"'):
            self.assertIn(expected,actions)
        callback=actions.split('void reserveStoryCallback() {',1)[1].split('auto p = point();',1)[0]
        self.assertIn('if (host) return;',callback)
        self.assertIn('powerRequest.acknowledge(on)',SOURCE)
        self.assertIn('lastMechanismDenial',SOURCE)


if __name__ == '__main__':
    unittest.main()
