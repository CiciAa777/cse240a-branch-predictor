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
// TODO:Student Information
//
const char *studentName = "NAME";
const char *studentID   = "PID";
const char *email       = "EMAIL";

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


//------------------------------------//
//        Predictor Functions         //
//------------------------------------//

// Train a two-bit counter without wrapping past either endpoint.
static uint8_t
update_counter(uint8_t counter, uint8_t outcome)
{
  if (outcome == TAKEN) {
    return counter < ST ? counter + 1 : ST;
  }
  return counter > SN ? counter - 1 : SN;
}

// Initialize the predictor
//
void
init_predictor()
{
  free(gshare_counters);
  gshare_counters = NULL;

  if (bpType == GSHARE) {
    // History cannot exceed the PC width or the table-size shift width.
    if (ghistoryBits < 0 || ghistoryBits > 32 ||
        (unsigned int)ghistoryBits >= sizeof(size_t) * CHAR_BIT) {
      fprintf(stderr, "Unsupported Gshare history length: %d\n", ghistoryBits);
      exit(EXIT_FAILURE);
    }

    size_t entries = (size_t)1 << ghistoryBits;
    gshare_mask = (uint32_t)(entries - 1);
    gshare_history = 0;
    gshare_counters = malloc(entries * sizeof(*gshare_counters));
    if (gshare_counters == NULL) {
      fprintf(stderr, "Unable to allocate Gshare prediction table\n");
      exit(EXIT_FAILURE);
    }
    memset(gshare_counters, WN, entries * sizeof(*gshare_counters));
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
    case TOURNAMENT:
    case CUSTOM:
      // TODO: Implement the remaining prediction schemes.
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
  }
  // TODO: Implement Tournament and Custom training.
}
