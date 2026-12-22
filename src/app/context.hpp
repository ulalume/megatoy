#pragma once

#include "app/state.hpp"

struct AppServices;

/// The running app, as what it does and what draws it take it. Callbacks keep
/// a reference to it, so it is one object that outlives them.
struct AppContext {
  AppServices &services;
  AppState &state;
};
