#ifndef SENSOR_DRIVER_H
#define SENSOR_DRIVER_H
#include "sensor_types.h"

#define SENSOR_OK 0
#define SENSOR_DEGRADED 1

int sensor_driver_init(void);
int sensor_driver_read(sensor_t *data);


#endif /* SENSOR_DRIVER_H */