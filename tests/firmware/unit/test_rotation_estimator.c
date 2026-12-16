#include "test_harness.h"

#include "rotation_estimator.h"
#include "rotation_sync.h"

int main(void)
{
    RotationEstimator e;
    rotation_estimator_init(&e, ROTATION_SIM_PERIOD_US);

    rotation_estimator_note_edge(&e, 1000000ull);
    TEST_CHECK(e.sync_ok);
    TEST_CHECK_EQ_U32(e.rev_count, 1);
    TEST_CHECK_EQ_U32(e.period_us, ROTATION_SIM_PERIOD_US);

    rotation_estimator_note_edge(&e, 1000000ull + 60000ull);
    TEST_CHECK_EQ_U32(e.rev_count, 2);
    /* The first sample replaces the default (here they happen to be equal). */
    TEST_CHECK_EQ_U32(e.period_us, 60000u);
    TEST_CHECK_EQ_U32(rotation_estimator_rpm(&e), 1000u);

    /* Bounce < 5 ms ignored for EMA and no longer counts as an edge. */
    uint32_t before = e.period_us;
    TEST_CHECK(!rotation_estimator_note_edge(&e, e.last_edge_us + 1000ull));
    TEST_CHECK_EQ_U32(e.rev_count, 2);
    TEST_CHECK_EQ_U32(e.last_edge_us, 1060000u);
    TEST_CHECK_EQ_U32(e.period_us, before);

    /* Sync loss */
    e.sim = false;
    TEST_CHECK(rotation_estimator_check_loss(&e, e.last_edge_us + 300000ull));
    TEST_CHECK(!e.sync_ok);

    /* Sticky: a second check while still timed out does not re-fire. */
    TEST_CHECK(!rotation_estimator_check_loss(&e, e.last_edge_us + 400000ull));

    /* Hand speed (docs/bring-up.md): a gap past the sync-loss limit but within the period
     * limit drops sync between pulses, yet still moves the speed estimate. */
    RotationEstimator hand;
    rotation_estimator_init(&hand, ROTATION_SIM_PERIOD_US);
    TEST_CHECK(!hand.hand_spin); /* production is the default build */
    hand.hand_spin = true;       /* as with -DROTATION_HAND_SPIN=1 */
    uint64_t t = 1000000ull;
    /* A slow hand rhythm, near the floor: sync holds between pulses (the loss
     * delay follows the period) and the estimate converges on it. */
    const uint32_t medium_gap = ROT_EST_MAX_PERIOD_US * 9u / 10u;
    for (int i = 0; i < 40; i++) {
        rotation_estimator_note_edge(&hand, t);
        TEST_CHECK(hand.sync_ok);
        TEST_CHECK(!rotation_estimator_check_loss(&hand, t + medium_gap - 1000ull));
        t += medium_gap;
    }
    TEST_CHECK(hand.period_us > medium_gap - 10u && hand.period_us <= medium_gap);
    /* A pause of a few periods loses sync; by hand the gap still counts. */
    TEST_CHECK(rotation_estimator_check_loss(&hand, t - medium_gap +
                                             rotation_estimator_loss_timeout_us(&hand) + 1ull));

    /* Slower than the period limit: sync still flashes on each pulse, but the estimate
     * ignores the gap, so rpm keeps its previous value. */
    uint32_t held = hand.period_us;
    t += ROT_EST_MAX_PERIOD_US + 1u;
    rotation_estimator_note_edge(&hand, t);
    TEST_CHECK(hand.sync_ok);
    TEST_CHECK_EQ_U32(hand.period_us, held);

    /* After a reset the first sample seeds the estimate directly, so the very
     * next scan has the right angular scale; later samples are averaged. */
    RotationEstimator fast;
    rotation_estimator_init(&fast, ROTATION_SIM_PERIOD_US);
    rotation_estimator_note_edge(&fast, 2000000ull);
    rotation_estimator_note_edge(&fast, 2000000ull + 42857ull);
    TEST_CHECK_EQ_U32(fast.period_us, 42857u);
    rotation_estimator_note_edge(&fast, 2000000ull + 42857ull + 40000ull);
    /* Production averages half and half (bring-up: 3/4 old). */
    TEST_CHECK_EQ_U32(fast.period_us, (42857u + 40000u) / 2u);
    rotation_estimator_reset(&fast, ROTATION_SIM_PERIOD_US);
    rotation_estimator_note_edge(&fast, 3000000ull);
    TEST_CHECK_EQ_U32(fast.period_us, ROTATION_SIM_PERIOD_US); /* no sample yet */
    rotation_estimator_note_edge(&fast, 3000000ull + 30000ull);
    TEST_CHECK_EQ_U32(fast.period_us, 30000u);
    /* A rejected sample (bounce) does not use up the seed. */
    rotation_estimator_reset(&fast, ROTATION_SIM_PERIOD_US);
    rotation_estimator_note_edge(&fast, 4000000ull);
    rotation_estimator_note_edge(&fast, 4000000ull + 1000ull);
    rotation_estimator_note_edge(&fast, 4000000ull + 25000ull);
    TEST_CHECK_EQ_U32(fast.period_us, 25000u);
    /* A 300 ms dropout at speed. Production: the gap is not a period; the
     * first edge after the loss only re-arms, the next period seeds afresh. */
    RotationEstimator drop;
    rotation_estimator_init(&drop, ROTATION_SIM_PERIOD_US);
    uint64_t td = 1000000ull;
    for (int i = 0; i < 5; i++) {
        rotation_estimator_note_edge(&drop, td);
        td += 43000ull;
    }
    td += 300000ull - 43000ull;
    TEST_CHECK(rotation_estimator_check_loss(&drop, td - 1000ull));
    rotation_estimator_note_edge(&drop, td);
    TEST_CHECK_EQ_U32(drop.period_us, 43000u);
    rotation_estimator_note_edge(&drop, td + 41000ull);
    TEST_CHECK_EQ_U32(drop.period_us, 41000u);
    /* Bring-up keeps the edge and averages the gap in, as a hand turn needs. */
    RotationEstimator hdrop;
    rotation_estimator_init(&hdrop, ROTATION_SIM_PERIOD_US);
    hdrop.hand_spin = true;
    td = 1000000ull;
    for (int i = 0; i < 5; i++) {
        rotation_estimator_note_edge(&hdrop, td);
        td += 43000ull;
    }
    td += 300000ull - 43000ull;
    TEST_CHECK(rotation_estimator_check_loss(&hdrop, td - 1000ull));
    rotation_estimator_note_edge(&hdrop, td);
    TEST_CHECK_EQ_U32(hdrop.period_us, (43000u * 3u + 300000u) / 4u);

    /* Production glitches: a missed pulse (double period) or an extra one
     * (half) is ignored; three outliers in a row replace the estimate. */
    RotationEstimator g;
    rotation_estimator_init(&g, ROTATION_SIM_PERIOD_US);
    uint64_t tg = 1000000ull;
    rotation_estimator_note_edge(&g, tg);
    rotation_estimator_note_edge(&g, tg += 40000ull);
    TEST_CHECK_EQ_U32(g.period_us, 40000u);
    rotation_estimator_note_edge(&g, tg += 80000ull); /* missed pulse */
    TEST_CHECK_EQ_U32(g.period_us, 40000u);
    rotation_estimator_note_edge(&g, tg += 20000ull); /* extra pulse */
    TEST_CHECK_EQ_U32(g.period_us, 40000u);
    rotation_estimator_note_edge(&g, tg += 41000ull); /* back to normal */
    TEST_CHECK_EQ_U32(g.period_us, 40500u);
    rotation_estimator_note_edge(&g, tg += 25000ull);
    rotation_estimator_note_edge(&g, tg += 25000ull);
    TEST_CHECK_EQ_U32(g.period_us, 40500u); /* two outliers: still a glitch */
    rotation_estimator_note_edge(&g, tg += 25000ull);
    TEST_CHECK_EQ_U32(g.period_us, 25000u); /* three: the estimate was wrong */
    /* Tracking a motor speeding up 3 % per turn: within about 3 % each turn. */
    uint32_t p = 25000u;
    for (int i = 0; i < 20; i++) {
        p = p * 97u / 100u;
        rotation_estimator_note_edge(&g, tg += p);
        TEST_CHECK(g.period_us <= p + p * 4u / 100u);
    }
    /* Production refuses periods past the sync-loss limit; bring-up takes them. */
    RotationEstimator slow;
    rotation_estimator_init(&slow, ROTATION_SIM_PERIOD_US);
    rotation_estimator_note_edge(&slow, 1000000ull);
    rotation_estimator_note_edge(&slow, 1000000ull + ROT_EST_MAX_PERIOD_US + 1000ull);
    TEST_CHECK_EQ_U32(slow.period_us, ROTATION_SIM_PERIOD_US); /* under 60 RPM: refused */

    /* 60 RPM works: a 1 s period is accepted and sync holds between pulses. */
    RotationEstimator floor60;
    rotation_estimator_init(&floor60, ROTATION_SIM_PERIOD_US);
    uint64_t tf = 1000000ull;
    for (int i = 0; i < 5; i++) {
        rotation_estimator_note_edge(&floor60, tf);
        TEST_CHECK(!rotation_estimator_check_loss(&floor60, tf + 999000ull));
        tf += 1000000ull;
    }
    TEST_CHECK_EQ_U32(floor60.period_us, 1000000u);
    TEST_CHECK_EQ_U32(rotation_estimator_rpm(&floor60), 60u);
    /* The loss delay follows the speed: 3 periods, at least the minimum. */
    TEST_CHECK_EQ_U32(rotation_estimator_loss_timeout_us(&floor60), 3000000u);
    RotationEstimator quick;
    rotation_estimator_init(&quick, ROTATION_SIM_PERIOD_US);
    TEST_CHECK_EQ_U32(rotation_estimator_loss_timeout_us(&quick),
                      ROT_EST_MAX_PERIOD_US + ROT_EST_MAX_PERIOD_US / 4u);
    rotation_estimator_note_edge(&quick, 1000000ull);
    rotation_estimator_note_edge(&quick, 1000000ull + 10000ull); /* 6000 RPM */
    TEST_CHECK_EQ_U32(rotation_estimator_loss_timeout_us(&quick), ROT_EST_LOSS_MIN_US);
    rotation_estimator_note_edge(&quick, 1000000ull + 20000ull);
    TEST_CHECK(rotation_estimator_check_loss(&quick, 1020000ull + ROT_EST_LOSS_MIN_US + 1ull));

    /* At 250 RPM a 15-degree echo looks like a valid 6000 RPM turn. */
    RotationEstimator ir;
    rotation_estimator_init(&ir, ROTATION_SIM_PERIOD_US);
    uint64_t index = 1000000;
    for (int turn = 0; turn < 8; ++turn, index += 240000) {
        TEST_CHECK(!rotation_estimator_check_loss(&ir, index - 1));
        TEST_CHECK(rotation_estimator_accept_index(&ir, index) == (turn >= 3));
        TEST_CHECK(!rotation_estimator_accept_index(&ir, index + 10000));
        if (turn >= 3) {
            TEST_CHECK(!rotation_estimator_accept_index(&ir, index + 120000));
            TEST_CHECK_EQ_U32(rotation_estimator_rpm(&ir), 250);
        }
    }
    TEST_CHECK_EQ_U32(ir.rev_count, 5);
    /* Miss a turn, then stop and reacquire at a different speed. */
    index += 240000;
    TEST_CHECK(rotation_estimator_accept_index(&ir, index));
    TEST_CHECK_EQ_U32(ir.period_us, 240000);
    index += rotation_estimator_loss_timeout_us(&ir) + 1;
    TEST_CHECK(rotation_estimator_check_loss(&ir, index));
    TEST_CHECK(!rotation_estimator_accept_index(&ir, index));
    TEST_CHECK(!rotation_estimator_accept_index(&ir, index + 40000));
    TEST_CHECK(!rotation_estimator_accept_index(&ir, index + 80000));
    TEST_CHECK(rotation_estimator_accept_index(&ir, index + 120000));
    TEST_CHECK_EQ_U32(ir.period_us, 40000);

    /* One half-turn reflection during acquisition must not double the RPM. */
    rotation_estimator_reset(&ir, ROTATION_SIM_PERIOD_US);
    for (int i = 0; i <= 8; ++i) {
        if (i == 1 || i % 2 == 0) {
            TEST_CHECK(rotation_estimator_accept_index(&ir, 1000000 + i * 20000) == (i == 8));
        }
    }
    TEST_CHECK_EQ_U32(ir.period_us, 40000);

    /* A missed turn near the speed limit must not move the anchor if
     * the inferred period is too short. */
    rotation_estimator_reset(&ir, ROTATION_SIM_PERIOD_US);
    for (int i = 0; i <= 3; ++i) {
        rotation_estimator_accept_index(&ir, 1000000 + i * ROT_EST_MIN_PERIOD_US);
    }
    uint64_t anchor = ir.last_edge_us;
    TEST_CHECK(ir.seeded);
    TEST_CHECK(!rotation_estimator_accept_index(&ir, anchor + 2 * ROT_EST_MIN_PERIOD_US - 2));
    TEST_CHECK(ir.last_edge_us == anchor);
    TEST_CHECK(rotation_estimator_accept_index(&ir, anchor + 2 * ROT_EST_MIN_PERIOD_US));

    return test_finish("rotation_estimator");
}
