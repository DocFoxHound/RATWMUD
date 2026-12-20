-- 0084_landmark_kinds_v2.sql: Expand world.landmarks kind taxonomy with 9 distinct new POI archetypes
-- (barrow, grotto, mine, oasis, orchard, boneyard, boardwalk, beacon, arch) for rich realm-wide variety.
ALTER TABLE world.landmarks DROP CONSTRAINT IF EXISTS landmarks_kind_check;
ALTER TABLE world.landmarks
    ADD CONSTRAINT landmarks_kind_check
    CHECK (kind IN (
        'landmark','ruin','camp','cairn','shrine','trailhead','den','wreck','clue','spring','outlook',
        'barrow','grotto','mine','oasis','orchard','boneyard','boardwalk','beacon','arch'
    ));
