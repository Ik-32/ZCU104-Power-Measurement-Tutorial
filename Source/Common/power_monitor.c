#include "power_monitor.h"

#include "xiicps.h"
#include "xparameters.h"
#include "xil_printf.h"
#include "xtime_l.h"

/* PS I2C1 */
#define POWER_I2C_DEVICE_ID  XPAR_PSU_I2C_1_DEVICE_ID
#define POWER_I2C_SCLK_HZ    100000U

/* ZCU104 I2C topology */
#define TCA9548A_ADDR         0x74U
#define TCA9548A_CH3          0x08U

#define INA226_ADDR           0x40U

/* INA226 registers */
#define INA226_REG_CONFIG     0x00U
#define INA226_REG_SHUNT      0x01U
#define INA226_REG_BUS        0x02U
#define INA226_REG_MFG_ID     0xFEU
#define INA226_REG_DIE_ID     0xFFU

static XIicPs g_iic;


static int i2c_wait_idle(void)
{
    XTime start, now;
    XTime_GetTime(&start);
    while (XIicPs_BusIsBusy(&g_iic)) {
        XTime_GetTime(&now);
        if (now - start >= COUNTS_PER_SECOND / 20U) return XST_FAILURE;
    }

    return XST_SUCCESS;
}


static int tca9548a_select_channel(u8 mask)
{
    int status;

    if (i2c_wait_idle() != XST_SUCCESS) return XST_FAILURE;

    status = XIicPs_MasterSendPolled(
        &g_iic,
        &mask,
        1U,
        TCA9548A_ADDR
    );

    if (status != XST_SUCCESS) {
        return XST_FAILURE;
    }

    if (i2c_wait_idle() != XST_SUCCESS) return XST_FAILURE;

    return XST_SUCCESS;
}


static int ina226_read_u16(u8 reg_addr, u16 *value)
{
    u8 rx[2];
    int status;

    if (value == NULL || i2c_wait_idle() != XST_SUCCESS) {
        return XST_FAILURE;
    }

    /*
     * Register pointer write + repeated START + read.
     */
    if (XIicPs_SetOptions(&g_iic, XIICPS_REP_START_OPTION) != XST_SUCCESS) return XST_FAILURE;

    status = XIicPs_MasterSendPolled(
        &g_iic,
        &reg_addr,
        1U,
        INA226_ADDR
    );

    if (status != XST_SUCCESS) {
        XIicPs_ClearOptions(
            &g_iic,
            XIICPS_REP_START_OPTION
        );
        return XST_FAILURE;
    }

    /*
     * AMD example follows the same pattern:
     * Set REP_START -> Send register pointer
     * -> Clear option -> Receive data.
     */
    if (XIicPs_ClearOptions(&g_iic, XIICPS_REP_START_OPTION) != XST_SUCCESS) return XST_FAILURE;

    status = XIicPs_MasterRecvPolled(
        &g_iic,
        rx,
        2U,
        INA226_ADDR
    );

    if (status != XST_SUCCESS) {
        return XST_FAILURE;
    }

    if (i2c_wait_idle() != XST_SUCCESS) return XST_FAILURE;

    /*
     * INA226 transmits MSB first.
     */
    *value = ((u16)rx[0] << 8) | (u16)rx[1];

    return XST_SUCCESS;
}


int power_monitor_init(void)
{
    XIicPs_Config *config;
    int status;

    config = XIicPs_LookupConfig(POWER_I2C_DEVICE_ID);

    if (config == NULL || config->BaseAddress != XPAR_PSU_I2C_1_BASEADDR ||
        config->BaseAddress != 0xFF030000U) {
        xil_printf("POWER: XIicPs config not found\r\n");
        return XST_FAILURE;
    }

    status = XIicPs_CfgInitialize(
        &g_iic,
        config,
        config->BaseAddress
    );

    if (status != XST_SUCCESS) {
        xil_printf("POWER: I2C init failed\r\n");
        return XST_FAILURE;
    }

    status = XIicPs_SelfTest(&g_iic);

    if (status != XST_SUCCESS) {
        xil_printf("POWER: I2C self-test failed\r\n");
        return XST_FAILURE;
    }

    if (XIicPs_SetSClk(&g_iic, POWER_I2C_SCLK_HZ) != XST_SUCCESS)
        return XST_FAILURE;

    /*
     * U34 Port 3 -> INA226 U183
     */
    status = tca9548a_select_channel(
        TCA9548A_CH3
    );

    if (status != XST_SUCCESS) {
        xil_printf("POWER: I2C mux select failed\r\n");
        return XST_FAILURE;
    }

    return XST_SUCCESS;
}


int power_monitor_check_id(void)
{
    u16 mfg_id;
    u16 die_id;

    if (ina226_read_u16(
            INA226_REG_MFG_ID,
            &mfg_id) != XST_SUCCESS) {
        return XST_FAILURE;
    }

    if (ina226_read_u16(
            INA226_REG_DIE_ID,
            &die_id) != XST_SUCCESS) {
        return XST_FAILURE;
    }

    xil_printf(
        "INA226 Manufacturer ID : 0x%04x\r\n",
        mfg_id
    );

    xil_printf(
        "INA226 Die ID          : 0x%04x\r\n",
        die_id
    );

    if ((mfg_id != 0x5449U) ||
        ((die_id & 0xFFF0U) != 0x2260U)) {
        return XST_FAILURE;
    }

    return XST_SUCCESS;
}


int power_monitor_config(power_config_t *cfg)
{
    static const u16 times_us[] = {140,204,332,588,1100,2116,4156,8244};
    static const u16 averages[] = {1,4,16,64,128,256,512,1024};
    if (!cfg || ina226_read_u16(INA226_REG_CONFIG, &cfg->raw) != XST_SUCCESS)
        return XST_FAILURE;
    cfg->mode = cfg->raw & 7;
    cfg->bus_us = times_us[(cfg->raw >> 6) & 7];
    cfg->shunt_us = times_us[(cfg->raw >> 3) & 7];
    cfg->avg = averages[(cfg->raw >> 9) & 7];
    cfg->period_us = (u32)cfg->avg * (cfg->bus_us + cfg->shunt_us);
    return XST_SUCCESS;
}

int power_monitor_read(power_sample_t *s)
{
    u16 shunt;
    if (!s || ina226_read_u16(INA226_REG_BUS, &s->bus_raw) != XST_SUCCESS ||
        ina226_read_u16(INA226_REG_SHUNT, &shunt) != XST_SUCCESS)
        return XST_FAILURE;
    s->shunt_raw = (s16)shunt;
    s->bus_uv = (u32)s->bus_raw * 1250U;
    s->current_ua = (s32)s->shunt_raw * 500;
    s->power_pw = (s64)s->bus_uv * s->current_ua;
    return XST_SUCCESS;
}
