#pragma once
#include "vita_worker.h"

class VitaBackdrop : public VitaWorker
{
public:
    VitaBackdrop() : VitaWorker("Arcade backdrop") {}
};
