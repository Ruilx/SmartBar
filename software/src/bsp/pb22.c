#include "pb22.h"

#include "CH58x_common.h"

#define PB22_PIN GPIO_Pin_22

void pb22_init(void)
{
    GPIOB_ModeCfg(PB22_PIN, GPIO_ModeIN_PU);
}

int pb22_is_pressed(void)
{
    return GPIOB_ReadPortPin(PB22_PIN) == 0u;
}
