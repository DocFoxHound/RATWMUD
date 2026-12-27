// Default starting origin catalog (mirrors Data/Social/origins.json; used in central mode when an older
// central server does not yet serve `origins` in /rules).
import type {Json} from '../game/json.ts';

export const DefaultOrigins: Json[] = [
  {
    "id": "normal_street_thief",
    "tier": "normal",
    "warden": false,
    "name": "Sump Thief",
    "region": "Ridgemere — The Sump",
    "summary": "Wake in Ridgemere's rain-slick Sump alleys alongside Pip for a late-night wine drop to The Knucklebones. Learn equipping, parties, sneaking, and surviving the Watch.",
    "background": "Grew up running Ridgemere's rain-slick Sump alleys by sharp eyes, quiet paws, and quick wit.",
    "faction": "sump_syndicate",
    "factionName": "The Sump Syndicate",
    "startingStanding": 12,
    "hq": "The Knucklebones (Ridgemere Sump)",
    "teaches": [
      "Looting & equipping gear (Character → Equipment & Loadout)",
      "Forming a party & sneaking together ([W])",
      "Watch ambushes, injuries & Ridgemere survival"
    ],
    "spawnCount": 1
  }
];
