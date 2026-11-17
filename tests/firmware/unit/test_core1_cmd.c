#include "test_harness.h"

#include "core1_cmd.h"

int main(void)
{
    TEST_CHECK(!core1_should_abort(false, false));
    TEST_CHECK(core1_should_abort(true, false));
    TEST_CHECK(core1_should_abort(false, true));
    TEST_CHECK(core1_should_abort(true, true));

    TEST_CHECK_EQ_U32(CORE1_CMD_START, 1u);
    TEST_CHECK_EQ_U32(CORE1_CMD_STOP, 2u);
    TEST_CHECK(CORE1_CMD_START != CORE1_CMD_STOP);

    /* START words carry slot and generation; STOP stays a bare command. */
    uint32_t w = core1_start_word(1, 12345u);
    TEST_CHECK_EQ_U32(core1_word_cmd(w), CORE1_CMD_START);
    TEST_CHECK_EQ_U32(core1_word_slot(w), 1u);
    TEST_CHECK_EQ_U32(core1_word_gen(w), 12345u);
    w = core1_start_word(0, CORE1_GEN_MASK);
    TEST_CHECK_EQ_U32(core1_word_slot(w), 0u);
    TEST_CHECK_EQ_U32(core1_word_gen(w), CORE1_GEN_MASK);
    TEST_CHECK_EQ_U32(core1_word_gen(core1_start_word(0, CORE1_GEN_MASK + 1u)), 0u);
    TEST_CHECK_EQ_U32(core1_word_cmd(CORE1_CMD_STOP), CORE1_CMD_STOP);

    return test_finish("core1_cmd");
}
