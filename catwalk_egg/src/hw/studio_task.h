// studio_task.h
// Paints the cat (luna::CatStudio) on a FreeRTOS task of its own, on the core the app's loop doesn't
// use, with a helper on the loop's core for a pack: a hatched cat's 20 clips take a while, and the
// egg goes on meanwhile.
#pragma once

#include "../core/cat_studio.h"

// Starts the task. False when it could not be made.
bool startStudioTask(luna::CatStudio& studio);
