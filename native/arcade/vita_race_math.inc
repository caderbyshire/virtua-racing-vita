// Included once after the generated V60 class and the board declaration.
bool v60_gen::racing_math(unsigned kind, uint32_t left, uint32_t right, uint32_t read_pc, unsigned dest)
{
    if (rec::cycles <= 32 || irq_line_up() || m_stall_io || m_reg[23] != 0xd80000 || m_reg[24] != 0xd80010)
        return false;
    uint32_t result;
    if (!static_cast<model1 &>(m_bus).racing_binary(kind, left, right, read_pc, result))
        return false;
    // Materialise IN.W's state even when its destination aliases a port register.
    m_instflags = 0x20 | dest;
    m_amflag = m_flag1 = 0;
    m_op1 = m_amout = 0xd80000;
    m_amlength1 = 1;
    m_amlength2 = 0;
    m_reg[dest] = m_modwritevalw = result;
    rec::cycles -= 32;
    return true;
}
