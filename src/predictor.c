//========================================================//
//  predictor.c                                           //
//  Source file for the Branch Predictor                  //
//                                                        //
//  Implement the various branch predictors below as      //
//  described in the README                               //
//========================================================//
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include "predictor.h"

//
// Student Information
//
const char *studentName = "Xiyin Xu";
const char *studentID   = "200280770";
const char *email       = "xix015@ucsd.edu";

//------------------------------------//
//      Predictor Configuration       //
//------------------------------------//

// Handy Global for use in output routines
const char *bpName[4] = { "Static", "Gshare",
                          "Tournament", "Custom" };

int ghistoryBits; // Number of bits used for Global History
int lhistoryBits; // Number of bits used for Local History
int pcIndexBits;  // Number of bits used for PC index
int bpType;       // Branch Prediction Type
int verbose;

//------------------------------------//
//      Predictor Data Structures     //
//------------------------------------//

static uint8_t *gshare_counters;
static uint32_t gshare_history;
static uint32_t gshare_mask;

static uint8_t *tournament_global_counters;
static uint8_t *tournament_local_counters;
// Choice states 0/1 select global; states 2/3 select local.
static uint8_t *tournament_choice;
static uint32_t *tournament_local_history;
static uint32_t tournament_history;
static uint32_t tournament_global_mask;
static uint32_t tournament_local_mask;
static uint32_t tournament_pc_mask;

// Custom: combine local prediction with Gshare and a per-PC chooser.
// Algorithm background: Scott McFarling, Combining Branch Predictors (1993),
// https://www.ece.ucdavis.edu/~akella/270W05/mcfarling93combining.pdf
// The implementation and allocation below are specific to this project.
//
// Actual stored state, including unused bits within the C history types:
//   global counters: 8192 * 2 bits = 16384 bits (packed)
//   local histories: 2048 * 16 bits = 32768 bits (12 useful bits each)
//   local counters:  4096 * 2 bits =  8192 bits (packed)
//   choice counters: 4096 * 2 bits =  8192 bits (packed)
//   global history:    1 * 32 bits =    32 bits (13 useful bits)
//   total: 65568 bits = 8196 bytes, including structure padding.
// There are no saved prediction indices, heap allocations, or other mutable
// Custom state. Masks and sizes are compile-time constants.
#define CUSTOM_GLOBAL_BITS 13
#define CUSTOM_LOCAL_BITS  12
#define CUSTOM_PC_BITS     11
#define CUSTOM_PATTERN_BITS 12
#define CUSTOM_CHOICE_BITS 12
#define CUSTOM_GLOBAL_MASK ((1u << CUSTOM_GLOBAL_BITS) - 1)
#define CUSTOM_LOCAL_MASK  ((1u << CUSTOM_LOCAL_BITS) - 1)
#define CUSTOM_PC_MASK     ((1u << CUSTOM_PC_BITS) - 1)
#define CUSTOM_PATTERN_MASK ((1u << CUSTOM_PATTERN_BITS) - 1)
#define CUSTOM_CHOICE_MASK ((1u << CUSTOM_CHOICE_BITS) - 1)

struct custom_state {
  uint32_t global_history;
  uint16_t local_history[1u << CUSTOM_PC_BITS];
  uint8_t global_counters[(1u << CUSTOM_GLOBAL_BITS) / 4];
  uint8_t local_counters[(1u << CUSTOM_PATTERN_BITS) / 4];
  // As in Tournament, choice states 0/1 select global and 2/3 select local.
  uint8_t choice[(1u << CUSTOM_CHOICE_BITS) / 4];
};
static struct custom_state custom;
typedef char custom_state_must_fit_budget[
    sizeof(struct custom_state) * CHAR_BIT <= 64 * 1024 + 256 ? 1 : -1];


//------------------------------------//
//        Predictor Functions         //
//------------------------------------//

// Check lengths before computing table sizes or history masks.
static size_t
table_entries(int bits, const char *description)
{
  if (bits < 0 || bits > 32 ||
      (unsigned int)bits >= sizeof(size_t) * CHAR_BIT) {
    fprintf(stderr, "Unsupported %s length: %d\n", description, bits);
    exit(EXIT_FAILURE);
  }
  return (size_t)1 << bits;
}

// Train a two-bit counter without wrapping past either endpoint.
static uint8_t
update_counter(uint8_t counter, uint8_t outcome)
{
  if (outcome == TAKEN) {
    return counter < ST ? counter + 1 : ST;
  }
  return counter > SN ? counter - 1 : SN;
}

// Four independent two-bit counters occupy each byte, low counter first.
static uint8_t
packed_counter(const uint8_t *table, uint32_t index)
{
  return (table[index >> 2] >> ((index & 3u) * 2)) & 3u;
}

static void
train_packed_counter(uint8_t *table, uint32_t index, uint8_t outcome)
{
  unsigned int shift = (index & 3u) * 2;
  uint8_t counter = update_counter(packed_counter(table, index), outcome);
  table[index >> 2] = (table[index >> 2] & ~(3u << shift)) | (counter << shift);
}

// Initialize the predictor
//
void
init_predictor()
{
  free(gshare_counters);
  gshare_counters = NULL;
  free(tournament_global_counters);
  free(tournament_local_counters);
  free(tournament_choice);
  free(tournament_local_history);
  tournament_global_counters = NULL;
  tournament_local_counters = NULL;
  tournament_choice = NULL;
  tournament_local_history = NULL;

  if (bpType == GSHARE) {
    size_t entries = table_entries(ghistoryBits, "Gshare history");
    gshare_mask = (uint32_t)(entries - 1);
    gshare_history = 0;
    gshare_counters = malloc(entries * sizeof(*gshare_counters));
    if (gshare_counters == NULL) {
      fprintf(stderr, "Unable to allocate Gshare prediction table\n");
      exit(EXIT_FAILURE);
    }
    memset(gshare_counters, WN, entries * sizeof(*gshare_counters));
  } else if (bpType == TOURNAMENT) {
    size_t global_entries = table_entries(ghistoryBits, "Tournament global history");
    size_t local_entries = table_entries(lhistoryBits, "Tournament local history");
    size_t pc_entries = table_entries(pcIndexBits, "Tournament PC index");
    tournament_global_mask = (uint32_t)(global_entries - 1);
    tournament_local_mask = (uint32_t)(local_entries - 1);
    tournament_pc_mask = (uint32_t)(pc_entries - 1);
    tournament_history = 0;

    tournament_global_counters = malloc(global_entries);
    tournament_local_counters = malloc(local_entries);
    tournament_choice = malloc(global_entries);
    tournament_local_history = calloc(pc_entries, sizeof(*tournament_local_history));
    if (tournament_global_counters == NULL || tournament_local_counters == NULL ||
        tournament_choice == NULL || tournament_local_history == NULL) {
      fprintf(stderr, "Unable to allocate Tournament prediction tables\n");
      exit(EXIT_FAILURE);
    }
    memset(tournament_global_counters, WN, global_entries);
    memset(tournament_local_counters, WN, local_entries);
    // WN = 1 is weakly global under the choice encoding above.
    memset(tournament_choice, WN, global_entries);
  } else if (bpType == CUSTOM) {
    memset(&custom, 0, sizeof(custom));
    // 0x55 = 01 01 01 01: all four counters start weakly not taken/global.
    memset(custom.global_counters, 0x55, sizeof(custom.global_counters));
    memset(custom.local_counters, 0x55, sizeof(custom.local_counters));
    memset(custom.choice, 0x55, sizeof(custom.choice));
  }
}

// Make a prediction for conditional branch instruction at PC 'pc'
// Returning TAKEN indicates a prediction of taken; returning NOTTAKEN
// indicates a prediction of not taken
//
uint8_t
make_prediction(uint32_t pc)
{
  // Make a prediction based on the bpType
  switch (bpType) {
    case STATIC:
      return TAKEN;
    case GSHARE:
      return gshare_counters[(pc ^ gshare_history) & gshare_mask] >= WT
                 ? TAKEN : NOTTAKEN;
    case TOURNAMENT: {
      uint32_t local_index = tournament_local_history[pc & tournament_pc_mask];
      uint8_t counter = tournament_choice[tournament_history] < WT
                            ? tournament_global_counters[tournament_history]
                            : tournament_local_counters[local_index];
      return counter >= WT ? TAKEN : NOTTAKEN;
    }
    case CUSTOM: {
      uint32_t global_index = (pc ^ custom.global_history) & CUSTOM_GLOBAL_MASK;
      uint32_t history = custom.local_history[pc & CUSTOM_PC_MASK];
      // Share local counters by outcome pattern, as in Tournament.
      uint32_t local_index = history & CUSTOM_PATTERN_MASK;
      uint8_t counter = packed_counter(custom.choice, pc & CUSTOM_CHOICE_MASK) < WT
                            ? packed_counter(custom.global_counters, global_index)
                            : packed_counter(custom.local_counters, local_index);
      return counter >= WT ? TAKEN : NOTTAKEN;
    }
    default:
      break;
  }

  // If there is not a compatable bpType then return NOTTAKEN
  return NOTTAKEN;
}

// Train the predictor the last executed branch at PC 'pc' and with
// outcome 'outcome' (true indicates that the branch was taken, false
// indicates that the branch was not taken)
//
void
train_predictor(uint32_t pc, uint8_t outcome)
{
  if (bpType == GSHARE) {
    // Train the entry used for prediction, before shifting in this outcome.
    uint32_t index = (pc ^ gshare_history) & gshare_mask;
    gshare_counters[index] = update_counter(gshare_counters[index], outcome);
    gshare_history = ((gshare_history << 1) | outcome) & gshare_mask;
  } else if (bpType == TOURNAMENT) {
    uint32_t global_index = tournament_history;
    uint32_t pc_index = pc & tournament_pc_mask;
    uint32_t local_index = tournament_local_history[pc_index];
    uint8_t global_prediction = tournament_global_counters[global_index] >= WT;
    uint8_t local_prediction = tournament_local_counters[local_index] >= WT;

    // Train choice from the original predictions, only on disagreement.
    if (global_prediction != local_prediction) {
      tournament_choice[global_index] = update_counter(
          tournament_choice[global_index], local_prediction == outcome);
    }
    tournament_global_counters[global_index] = update_counter(
        tournament_global_counters[global_index], outcome);
    tournament_local_counters[local_index] = update_counter(
        tournament_local_counters[local_index], outcome);

    tournament_local_history[pc_index] =
        ((local_index << 1) | outcome) & tournament_local_mask;
    tournament_history = ((global_index << 1) | outcome) & tournament_global_mask;
  } else if (bpType == CUSTOM) {
    uint32_t global_index = (pc ^ custom.global_history) & CUSTOM_GLOBAL_MASK;
    uint32_t pc_index = pc & CUSTOM_PC_MASK;
    uint32_t history = custom.local_history[pc_index];
    uint32_t local_index = history & CUSTOM_PATTERN_MASK;
    uint32_t choice_index = pc & CUSTOM_CHOICE_MASK;
    uint8_t global_prediction = packed_counter(custom.global_counters, global_index) >= WT;
    uint8_t local_prediction = packed_counter(custom.local_counters, local_index) >= WT;

    if (global_prediction != local_prediction) {
      train_packed_counter(custom.choice, choice_index, local_prediction == outcome);
    }
    train_packed_counter(custom.global_counters, global_index, outcome);
    train_packed_counter(custom.local_counters, local_index, outcome);
    custom.local_history[pc_index] = ((history << 1) | outcome) & CUSTOM_LOCAL_MASK;
    custom.global_history =
        ((custom.global_history << 1) | outcome) & CUSTOM_GLOBAL_MASK;
  }
}
