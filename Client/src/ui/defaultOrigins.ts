// Default starting origin catalog (mirrors Data/Social/origins.json; used in central mode when an older
// central server does not yet serve `origins` in /rules).
import type {Json} from '../game/json.ts';

export const DefaultOrigins: Json[] = [
  {
    "id": "normal_street_thief",
    "tier": "normal",
    "warden": false,
    "name": "Street Thief in Ridgemere",
    "region": "Ridgemere \u2014 The Sump & Dockside",
    "summary": "Start in Ridgemere's rain-slick lower alleys. Learn sneaking, scenting patrols and hidden stashes, and surviving by wit and nose.",
    "background": "Grew up running Ridgemere's rain-slick alleys by sharp eyes, quiet paws, and a keen nose.",
    "faction": "sump_syndicate",
    "factionName": "The Sump Syndicate",
    "startingStanding": 12,
    "hq": "The Knucklebones (Ridgemere Sump)",
    "teaches": [
      "Sneaking & posture",
      "Scenting patrols & hidden caches (Smell)",
      "Alley survival & social street-smarts"
    ],
    "spawnCount": 1
  },
  {
    "id": "normal_noble",
    "tier": "normal",
    "warden": false,
    "name": "Noble in Ridgemere",
    "region": "Ridgemere \u2014 The Heights & Commons",
    "summary": "Begin among Ridgemere's terraced stone houses. Learn introductions, vouching, Houses and Chapters, and city politics.",
    "background": "Raised among Ridgemere's terraced stone houses, schooled in introductions, oaths, and House politics.",
    "faction": "council_of_houses",
    "factionName": "The Ridgemere Administration",
    "startingStanding": 12,
    "hq": "City Office & Ridgemere Commons",
    "teaches": [
      "Introductions & reputation",
      "Vouching & social standing",
      "Houses, Chapters & city intrigue"
    ],
    "spawnCount": 1
  },
  {
    "id": "normal_farmer",
    "tier": "normal",
    "warden": false,
    "name": "Farmer on a Distant Farm",
    "region": "Sunfields \u2014 Distant Hillside Farmstead",
    "summary": "Wake far south-east among golden slopes and orchards. Learn foraging, working the earth, scenting wildlife, and travelling the road to town.",
    "background": "Worked a sun-warmed hillside farmstead far from Ridgemere's smoke before setting out down the country road.",
    "faction": "wharf_caravan_guild",
    "factionName": "The Wharf & Caravan Guild",
    "startingStanding": 12,
    "hq": "Timberland Wharf Office (Ridgemere Wharf)",
    "teaches": [
      "Foraging & country craft",
      "Scenting soil, herbs & game",
      "Overland travel & market trade"
    ],
    "spawnCount": 1
  },
  {
    "id": "normal_wagon_guard",
    "tier": "normal",
    "warden": false,
    "name": "Wagon Escort Guard (Ambush Survivor)",
    "region": "Inter-Town Trade Roads (1 of 3 Wreck Sites)",
    "summary": "You were a hired security guard escorting a merchant wagon between towns when brigands slaughtered everyone else. Pull free of the wreckage (1 of 3 varied road sites), scent the killers' trail, salvage the waybill, and carry word back to Ridgemere.",
    "background": "Hired as a security guard escorting merchant wagons between towns\u2014the sole survivor of a brutal brigand ambush that killed everyone else in the crew.",
    "faction": "wharf_caravan_guild",
    "factionName": "The Wharf & Caravan Guild",
    "startingStanding": 12,
    "hq": "Timberland Wharf Office (Ridgemere Wharf)",
    "teaches": [
      "Scenting killer tracks (Smell)",
      "Examining wreck landmarks & foraging to survive",
      "Hunting brigands & reporting to Ridgemere"
    ],
    "spawnCount": 3
  },
  {
    "id": "normal_fenshore_mariner",
    "tier": "normal",
    "warden": false,
    "name": "Fenshore Boat-Hand",
    "region": "Fenshore \u2014 Southern Coastal Marshes",
    "summary": "Start along the lantern-lit southern fens and skiff landings. Learn coastal exploration, scenting drowned ruins, and hauling salvage north.",
    "background": "Poled flat-bottom skiffs across Fenshore's foggy channels and learned every salt-scent along the coast.",
    "faction": "wharf_caravan_guild",
    "factionName": "The Wharf & Caravan Guild",
    "startingStanding": 12,
    "hq": "Timberland Wharf Office (Ridgemere Wharf)",
    "teaches": [
      "Coastal exploration & landmarks",
      "Scenting hidden water-caches",
      "Long-road travel & salvage trade"
    ],
    "spawnCount": 1
  },
  {
    "id": "normal_highmere_trapper",
    "tier": "normal",
    "warden": false,
    "name": "Northern Trapper of Highmere",
    "region": "Highmere \u2014 Northern Foothills",
    "summary": "Begin in the crisp northern hills beneath the Whitefangs. Learn solo and pack hunting, nose-tracking game, and wilderness survival.",
    "background": "Ran northern snare-lines and tracked mountain deer beneath the Whitefang snowline before descending toward the shires.",
    "faction": "wildwood_trackers",
    "factionName": "The Wildwood Trackers",
    "startingStanding": 12,
    "hq": "Wildwood Trackers' Lodge (Greenholt)",
    "teaches": [
      "Solo & pack hunting (Hunt)",
      "Tracking game scents (Track & Smell)",
      "Wilderness stamina & rest"
    ],
    "spawnCount": 1
  },
  {
    "id": "gifted_platoon_soldier",
    "tier": "gifted",
    "warden": false,
    "name": "Specialized Combat Soldier (Platoon vs. Brigands)",
    "region": "Forward Patrol Camp \u2014 Hollow Watchtower",
    "summary": "Deploy with a specialized Ridgemere platoon preparing to strike a brigand stronghold. Learn how your Gifted abilities turn the tide of battle.",
    "background": "Trained as a Gifted specialist attached to a Ridgemere forward platoon tasked with breaking highway brigands.",
    "faction": "ridgemere_watch",
    "factionName": "The Ridgemere Watch",
    "startingStanding": 12,
    "hq": "The Watch House (Ridgemere)",
    "teaches": [
      "Using Gifted abilities in combat",
      "Coordinated fighting & RP Pace (P)",
      "Tracking brigand trails by rumor & scent"
    ],
    "spawnCount": 1
  },
  {
    "id": "gifted_port_merchant",
    "tier": "gifted",
    "warden": false,
    "name": "Traveling Merchant at Ridgemere's Port",
    "region": "Ridgemere Harbour Wharf",
    "summary": "Step off a coastal coaster onto Ridgemere's rain-washed Wharf. Learn harbour trade, social networking, and using your Gift subtly at work.",
    "background": "Arrived at Ridgemere's Wharf aboard a coastal trader with a sharp eye for cargo and a quiet, practical Gift.",
    "faction": "wharf_caravan_guild",
    "factionName": "The Wharf & Caravan Guild",
    "startingStanding": 12,
    "hq": "Timberland Wharf Office (Ridgemere Wharf)",
    "teaches": [
      "Harbour trade & pricing",
      "Work & everyday Gifted abilities",
      "Social introductions & Wharf rumors"
    ],
    "spawnCount": 1
  },
  {
    "id": "gifted_stone_scholar",
    "tier": "gifted",
    "warden": false,
    "name": "Scholar of the Seven Stones",
    "region": "Upper Mere \u2014 Ring of Seven Stones",
    "summary": "Begin at the ancient Ring of Seven Stones in the eastern wilds. Learn landmark exploration, deep scent reading, and disciplined Gift channeling.",
    "background": "An itinerant scholar drawn to ancient Concord stones, studying how wolf Gifts echo across old landmarks.",
    "faction": "old_stones_circle",
    "factionName": "Keepers of the Old Stones",
    "startingStanding": 12,
    "hq": "The Records Office & Ring of Seven Stones",
    "teaches": [
      "Scenting & examining ancient POIs",
      "Disciplined Gift channeling",
      "Overland expedition travel"
    ],
    "spawnCount": 1
  },
  {
    "id": "gifted_wildwood_scout",
    "tier": "gifted",
    "warden": false,
    "name": "Wildwood Scent-Scout",
    "region": "Greenholt \u2014 Rainwood Canopy",
    "summary": "Start deep beneath the moss-roofed hunter's blind of Greenholt. Pair your Gift with keen wolf senses to stalk game and uncover hidden caches.",
    "background": "Scouted the Rainwood timberlines with a quiet nose and a Gift honed for forest trails and stalking.",
    "faction": "wildwood_trackers",
    "factionName": "The Wildwood Trackers",
    "startingStanding": 12,
    "hq": "Wildwood Trackers' Lodge (Greenholt)",
    "teaches": [
      "Combining Gifts with Smell & Track",
      "Stealth & wilderness hunting",
      "Finding concealed forest POIs"
    ],
    "spawnCount": 1
  },
  {
    "id": "gifted_caravan_outrider",
    "tier": "gifted",
    "warden": false,
    "name": "Red-Waste Caravan Outrider",
    "region": "Ochre Canyons \u2014 Caravan Crossing",
    "summary": "Begin on the sun-baked eastern caravan rim. Learn desert stamina management, scenting oasis trails, and protecting trade routes with your Gift.",
    "background": "Rode point for salt-and-spice caravans skirting the Red Waste, using a sharp Gift to keep raiders at bay.",
    "faction": "wharf_caravan_guild",
    "factionName": "The Wharf & Caravan Guild",
    "startingStanding": 12,
    "hq": "Timberland Wharf Office (Ridgemere Wharf)",
    "teaches": [
      "Desert endurance & rest",
      "Using Gifts to guard roads",
      "Scent-reading canyon trails"
    ],
    "spawnCount": 1
  },
  {
    "id": "warden_whitefang_outpost",
    "tier": "quickened",
    "warden": true,
    "name": "Whitefang Outpost Initiate",
    "region": "Whitefang Warden Outpost (Snowy Mountains)",
    "summary": "Begin inside the snowbound Whitefang Warden Outpost. Study the Black-Wax Dispatch Board with Marshal Aldric Frosthem and master Quickened composure.",
    "background": "Sworn beneath the silver hem and posted to the snowbound Whitefang Warden Outpost far from Upper Accord.",
    "faction": "warden_order",
    "factionName": "The Warden Order",
    "startingStanding": 25,
    "hq": "Whitefang Warden Outpost (Northern Peaks)",
    "teaches": [
      "Warden Dispatch Board (claim dossiers from HUD)",
      "Quickened discipline & composure",
      "Broad Concord jurisdiction"
    ],
    "spawnCount": 1
  },
  {
    "id": "warden_coastal_envoy",
    "tier": "quickened",
    "warden": true,
    "name": "Coastal Eye's Field Envoy",
    "region": "Ridgemere \u2014 Sump & Wharf",
    "summary": "Arrive directly in Ridgemere's rainy lower quarters as an Order envoy. Learn urban rumor questioning (right-click residents) and measured Quickened authority.",
    "background": "Dispatched from the mountain passes straight into Ridgemere's rainy alleys to assist the Order's coastal Eye.",
    "faction": "warden_order",
    "factionName": "The Warden Order",
    "startingStanding": 25,
    "hq": "Whitefang Warden Outpost & Sump Infirmary",
    "teaches": [
      "Questioning locals for Maverick rumors (right-click)",
      "Urban Concord jurisdiction",
      "Measured Quickened power control"
    ],
    "spawnCount": 1
  },
  {
    "id": "warden_border_sentinel",
    "tier": "quickened",
    "warden": true,
    "name": "Northern Pass Border Sentinel",
    "region": "Whitefangs \u2014 Frostwatch Signal Tower",
    "summary": "Stand watch along the frozen eastern ridge near the Outpost. Learn mountain scent-tracking, offering Candidateship, and consensual custody via right-click.",
    "background": "Walked the high snow-passes around Frostwatch Signal Tower, watching for unbound Quickened trails crossing the peaks.",
    "faction": "warden_order",
    "factionName": "The Warden Order",
    "startingStanding": 25,
    "hq": "Whitefang Warden Outpost (Northern Peaks)",
    "teaches": [
      "High-pass scent & trail tracking",
      "Offering Candidateship (right-click Mavericks)",
      "Consensual Outpost custody (right-click Mavericks)"
    ],
    "spawnCount": 1
  },
  {
    "id": "maverick_alley_spark",
    "tier": "quickened",
    "warden": false,
    "name": "Sump Back-Alley Spark (Maverick)",
    "region": "South Ridgemere Coast \u2014 Sea-Cave Edge",
    "summary": "Awaken your Quickening along the hidden coves outside Ridgemere. Learn to use Quickened abilities OUT OF SIGHT of NPCs so no rumors reach the Wardens!",
    "background": "Awakened a fierce Quickening in Ridgemere's shadows and swore never to wear the Order's silver hem.",
    "faction": "sump_syndicate",
    "factionName": "The Sump Syndicate",
    "startingStanding": 12,
    "hq": "The Knucklebones (Ridgemere Sump)",
    "teaches": [
      "Using Quickened abilities without NPC witnesses",
      "Hiding trails (crouching & hoods)",
      "Watching live Maverick Alert heat notices"
    ],
    "spawnCount": 1
  },
  {
    "id": "maverick_hermit_awakening",
    "tier": "quickened",
    "warden": false,
    "name": "Highmere Hermit's Awakening (Maverick)",
    "region": "Highmere \u2014 Mountain Hermitage",
    "summary": "Discover your Quickening in mountain solitude uncomfortably close to the Warden Outpost. Master scent early-warning (click Smell) and keeping your name unknown.",
    "background": "Taught yourself to channel Quickened power in mountain solitude, listening to every shift of pine-scent on the wind.",
    "faction": "wildwood_trackers",
    "factionName": "The Wildwood Trackers",
    "startingStanding": 12,
    "hq": "Wildwood Trackers' Lodge (Greenholt)",
    "teaches": [
      "Practicing Quickening safely in solitude",
      "Using Smell to spot Wardens early",
      "Keeping your name off NPC rumor chains"
    ],
    "spawnCount": 1
  },
  {
    "id": "maverick_waste_exile",
    "tier": "quickened",
    "warden": false,
    "name": "Red-Waste Fugitive (Maverick)",
    "region": "Red Waste \u2014 Shaded Willow Oasis",
    "summary": "Start far off the Order's grid at a hidden desert oasis. Learn to control Quickened power in the wilds, approach towns discreetly, and slip Warden traps.",
    "background": "Fled beyond the canyon rims after your Quickening flared, carving out an unbound life far from Upper Accord.",
    "faction": "old_stones_circle",
    "factionName": "Keepers of the Old Stones",
    "startingStanding": 12,
    "hq": "The Records Office & Ring of Seven Stones",
    "teaches": [
      "Off-grid Quickened mastery",
      "Evading NPC sightings near settlements",
      "Handling Warden encounters (voluntary custody or slipping free)"
    ],
    "spawnCount": 1
  }
];
