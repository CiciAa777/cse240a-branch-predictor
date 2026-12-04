// Direct state fixtures verify packing and training without a second predictor.
// Include the implementation so the production interface/header stays unchanged.
#include <assert.h>
#include "../src/predictor.c"

int
main(void)
{
  bpType = CUSTOM;
  init_predictor();
  assert(sizeof(custom) == 8196);
  assert(sizeof(custom) * CHAR_BIT <= 64 * 1024 + 256);
  assert(custom.global_history == 0 && custom.local_history[0] == 0);
  assert(custom.global_counters[0] == 0x55);
  assert(custom.local_counters[0] == 0x55 && custom.choice[0] == 0x55);

  // Known byte values ensure adjacent lanes and bytes remain independent.
  train_packed_counter(custom.global_counters, 0, TAKEN);
  train_packed_counter(custom.global_counters, 3, NOTTAKEN);
  train_packed_counter(custom.global_counters, 4, TAKEN);
  assert(custom.global_counters[0] == 0x16);
  assert(custom.global_counters[1] == 0x56);
  train_packed_counter(custom.global_counters, 0, TAKEN);
  train_packed_counter(custom.global_counters, 0, TAKEN);
  assert(custom.global_counters[0] == 0x17);
  for (int i = 0; i < 5; ++i) {
    train_packed_counter(custom.global_counters, 0, NOTTAKEN);
  }
  assert(custom.global_counters[0] == 0x14);
  assert(custom.global_counters[1] == 0x56);
  train_packed_counter(custom.global_counters, 8191, TAKEN);
  assert(custom.global_counters[2047] == 0x95);
  assert(custom.local_counters[0] == 0x55);

  // Initially global is selected. Training must use the original disagreement.
  init_predictor();
  custom.global_counters[0] = 0x56; // global counter 0 = WT
  struct custom_state before = custom;
  assert(make_prediction(0) == TAKEN);
  assert(memcmp(&before, &custom, sizeof(custom)) == 0);
  train_predictor(0, NOTTAKEN);
  assert(custom.choice[0] == 0x56); // weakly local
  assert(custom.global_counters[0] == 0x55);
  assert(custom.local_counters[0] == 0x54);
  custom.global_counters[0] = 0x56;
  assert(make_prediction(0) == NOTTAKEN); // now select the local SN counter
  train_predictor(0, TAKEN);
  assert(custom.choice[0] == 0x55); // back to weakly global
  assert(custom.global_counters[0] == 0x57);
  assert(custom.local_counters[0] == 0x55);
  assert(custom.local_history[0] == 1 && custom.global_history == 1);

  // Both components being wrong must leave the chooser unchanged.
  init_predictor();
  custom.global_counters[0] = 0x56;
  custom.local_counters[0] = 0x57;
  custom.choice[0] = 0x56;
  train_predictor(0, NOTTAKEN);
  assert(custom.choice[0] == 0x56);

  // Raw low PC bits, global XOR, local pattern indexing, and both table updates.
  init_predictor();
  custom.global_history = 3;
  custom.local_history[5] = 6;
  custom.global_counters[1] = 0x65; // global index 5 XOR 3 = 6 is WT
  assert(make_prediction(0xf0000005u) == TAKEN);
  train_predictor(0xf0000005u, TAKEN);
  assert(custom.global_counters[1] == 0x75);
  assert(custom.local_counters[1] == 0x65); // local index = history 6
  assert(custom.local_counters[0] == 0x55);
  assert(custom.choice[1] == 0x51); // chooser index 5 moves toward global
  assert(custom.global_history == 7 && custom.local_history[5] == 13);
  assert(custom.local_history[4] == 0 && custom.local_history[6] == 0);

  custom.global_history = CUSTOM_GLOBAL_MASK;
  custom.local_history[5] = CUSTOM_LOCAL_MASK;
  train_predictor(0xf0000005u, TAKEN);
  assert(custom.global_history == CUSTOM_GLOBAL_MASK);
  assert(custom.local_history[5] == CUSTOM_LOCAL_MASK);

  init_predictor();
  assert(make_prediction(0) == NOTTAKEN);
  assert(custom.global_history == 0 && custom.local_history[5] == 0);
  printf("Custom packing, choice, indexing, reset, and budget checks passed (%zu bytes).\n",
         sizeof(custom));
  return 0;
}
