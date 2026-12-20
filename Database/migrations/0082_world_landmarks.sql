-- 0082_world_landmarks.sql: Inspectable world landmarks & points of interest (POIs) authored in Atlas and
-- surfaced in-game through wolf senses (windborne scent pulls, deep close-up smelling, visual examination,
-- listening, searching), automatic first-visit discovery, and Story Maker triggers (poi discovered/smelled/examined/searched).
CREATE TABLE IF NOT EXISTS world.landmarks (
    world_id       ratw_id NOT NULL REFERENCES world.worlds ON DELETE CASCADE,
    id             ratw_id NOT NULL,
    name           text NOT NULL CHECK (length(name) BETWEEN 1 AND 80),
    kind           text NOT NULL DEFAULT 'landmark'
                   CHECK (kind IN ('landmark','ruin','camp','cairn','shrine','trailhead','den','wreck','clue','spring','outlook')),
    cell_id        text NOT NULL,
    x              double precision NOT NULL,
    y              double precision NOT NULL,
    glyph          text NOT NULL DEFAULT '◈' CHECK (length(glyph) BETWEEN 1 AND 4),
    radius         double precision NOT NULL DEFAULT 8.0 CHECK (radius >= 1.0 AND radius <= 64.0),
    scent_summary  text NOT NULL DEFAULT '' CHECK (length(scent_summary) <= 240),
    scent_text     text NOT NULL DEFAULT '' CHECK (length(scent_text) <= 2000),
    scent_range    double precision NOT NULL DEFAULT 36.0 CHECK (scent_range >= 0.0 AND scent_range <= 160.0),
    scent_strength integer NOT NULL DEFAULT 2 CHECK (scent_strength BETWEEN 1 AND 3),
    look_text      text NOT NULL DEFAULT '' CHECK (length(look_text) <= 2000),
    listen_text    text NOT NULL DEFAULT '' CHECK (length(listen_text) <= 1000),
    search_text    text NOT NULL DEFAULT '' CHECK (length(search_text) <= 2000),
    story_hint     text NOT NULL DEFAULT '' CHECK (length(story_hint) <= 80),
    discoverable   boolean NOT NULL DEFAULT true,
    position       integer NOT NULL DEFAULT 0,
    PRIMARY KEY (world_id, id)
);
CREATE INDEX IF NOT EXISTS world_landmarks_cell ON world.landmarks (world_id, cell_id);

REVOKE ALL ON world.landmarks FROM PUBLIC;
GRANT SELECT, INSERT, UPDATE, DELETE ON world.landmarks TO ratw_editor, ratw_publisher, ratw_dm;
GRANT SELECT ON world.landmarks TO ratw_game;
