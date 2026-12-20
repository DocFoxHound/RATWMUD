import test from 'node:test';
import assert from 'node:assert/strict';
import {activeTrackedQuests} from './questTracker.ts';

test('activeTrackedQuests surfaces active, ready, and offered quests from snapshot.self.journal', () => {
    const journal = [
        {
            id: 'world-tno',
            title: 'Opening Paths of the Ungifted',
            quests: [
                {
                    id: 'q_normal_street_thief',
                    title: 'Alley Shadows of the Sump',
                    status: 'active',
                    objectives: [
                        {id: 'o1', label: 'Smell the Iron Sump Drain', done: false, open: true},
                        {id: 'o2', label: 'Speak with Theodora Ropemarsh', done: false, open: false},
                    ],
                },
                {
                    id: 'q_done',
                    title: 'Finished Errand',
                    status: 'done',
                    objectives: [{id: 'o1', label: 'All done', done: true}],
                },
            ],
        },
    ];
    const tracked = activeTrackedQuests(journal, {origin: 'normal_street_thief', title: 'Fallback', objective: 'Fallback obj'});
    assert.equal(tracked.length, 1);
    assert.equal(tracked[0].title, 'Alley Shadows of the Sump');
    assert.equal(tracked[0].statusLabel, 'Under way');
    assert.equal(tracked[0].objectives.length, 2);
    assert.equal(tracked[0].objectives[0].later, false);
    assert.equal(tracked[0].objectives[1].later, true);
});

test('activeTrackedQuests falls back to pendingOriginQuest until story_runner starts the live quest', () => {
    const tracked = activeTrackedQuests([], {
        origin: 'normal_street_thief',
        title: 'Alley Shadows of the Sump',
        objective: 'Smell the Iron Sump Drain three paces north of you.',
    });
    assert.equal(tracked.length, 1);
    assert.equal(tracked[0].title, 'Alley Shadows of the Sump');
    assert.equal(tracked[0].statusLabel, 'Opening Quest');
    assert.equal(tracked[0].objectives[0].text, 'Smell the Iron Sump Drain three paces north of you.');
    assert.equal(activeTrackedQuests([], null).length, 0);
});
