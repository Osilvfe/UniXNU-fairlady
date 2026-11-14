#pragma once
inline void *testCurrentTask;
inline void *current_task() { return testCurrentTask; }
