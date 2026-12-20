-- 0083_landmark_concealed.sql: Concealed landmarks (buried caches, hidden wall niches, faint spoor)
-- that cannot be spotted merely by walking past and require active /smell or attentive stillness to reveal.
ALTER TABLE world.landmarks
    ADD COLUMN IF NOT EXISTS concealed boolean NOT NULL DEFAULT false;
