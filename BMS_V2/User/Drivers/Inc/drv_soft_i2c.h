#ifndef DRV_SOFT_I2C_H
#define DRV_SOFT_I2C_H

#include "stm32f1xx_hal.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Reconstructed header: names are verified from the uploaded .c, but the
 * original enum order/numeric values were NOT supplied. Rebuild all users
 * of this header; preserve your original typedef if numeric ABI matters.
 */
typedef enum
{
    SOFT_I2C_OK = 0,
    SOFT_I2C_NACK = 1,
    SOFT_I2C_TIMEOUT = 2,
    SOFT_I2C_BUSY = 3,
    SOFT_I2C_PARAM_ERROR = 4,
    SOFT_I2C_ADD_ERROR = 5,
		SOFT_I2C_REG_ERROR = 6
} SoftI2C_Status;

/* Existing public signatures are unchanged; addresses are unshifted 7-bit. */
void SoftI2C_Init(void);
SoftI2C_Status SoftI2C_WriteRead(uint8_t addr, const uint8_t *tx,
                              uint16_t tx_len, uint8_t *rx, uint16_t rx_len);
SoftI2C_Status SoftI2C_Write(uint8_t addr, const uint8_t *data, uint16_t len);
SoftI2C_Status SoftI2C_Read(uint8_t addr, uint8_t *data, uint16_t len);
SoftI2C_Status SoftI2C_MemRead(uint8_t addr, uint8_t reg,
                            uint8_t *data, uint16_t len);
SoftI2C_Status SoftI2C_MemWrite(uint8_t addr, uint8_t reg,
                             const uint8_t *data, uint16_t len);
SoftI2C_Status SoftI2C_BusRecover(void);

/* Added so the existing void Init API can report timer initialization errors.
 * Does not check the slave or bus idle state. Call BusRecover explicitly.
 */
SoftI2C_Status SoftI2C_GetInitStatus(void);

#ifdef __cplusplus
}
#endif
#endif /* DRV_SOFT_I2C_H */
