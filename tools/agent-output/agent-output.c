// agent-output - sets the agent display's output size over zwlr_output_manager_v1.
//
// The headless output cage creates is wlroots' default 1280x720, and cage has no option to change it. Its
// output management protocol does take a custom mode, and the headless backend accepts any size, so this
// asks for one: a phone in portrait (390x844) or anything else a layout needs to be seen at. Every output is
// given the mode (the agent display has one).
//
// Usage:
//   agent-output WIDTH HEIGHT
//
// Exit status 0 when the compositor applied it, 1 otherwise.

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wayland-client.h>

#include "wlr-output-management-unstable-v1-client-protocol.h"

#define MAX_HEADS 8

static struct zwlr_output_manager_v1* manager = NULL;
static struct zwlr_output_head_v1* heads[MAX_HEADS];
static int headCount = 0;
static uint32_t configSerial = 0;
static bool configDone = false;
static int applyResult = -1;   // -1 pending, 0 failed or cancelled, 1 succeeded

// --- mode events: nothing needed, but every event needs a handler ---
static void modeSize(void* data, struct zwlr_output_mode_v1* mode, int32_t width, int32_t height)
{ (void)data; (void)mode; (void)width; (void)height; }
static void modeRefresh(void* data, struct zwlr_output_mode_v1* mode, int32_t refresh)
{ (void)data; (void)mode; (void)refresh; }
static void modePreferred(void* data, struct zwlr_output_mode_v1* mode) { (void)data; (void)mode; }
static void modeFinished(void* data, struct zwlr_output_mode_v1* mode) { (void)data; zwlr_output_mode_v1_destroy(mode); }
static const struct zwlr_output_mode_v1_listener modeListener = {
  .size = modeSize, .refresh = modeRefresh, .preferred = modePreferred, .finished = modeFinished,
};

// --- head events (bound at version 1: no make/model/serial/adaptive sync) ---
static void headName(void* data, struct zwlr_output_head_v1* head, const char* name)
{ (void)data; (void)head; (void)name; }
static void headDescription(void* data, struct zwlr_output_head_v1* head, const char* description)
{ (void)data; (void)head; (void)description; }
static void headPhysicalSize(void* data, struct zwlr_output_head_v1* head, int32_t width, int32_t height)
{ (void)data; (void)head; (void)width; (void)height; }
static void headMode(void* data, struct zwlr_output_head_v1* head, struct zwlr_output_mode_v1* mode)
{ (void)data; (void)head; zwlr_output_mode_v1_add_listener(mode, &modeListener, NULL); }
static void headEnabled(void* data, struct zwlr_output_head_v1* head, int32_t enabled)
{ (void)data; (void)head; (void)enabled; }
static void headCurrentMode(void* data, struct zwlr_output_head_v1* head, struct zwlr_output_mode_v1* mode)
{ (void)data; (void)head; (void)mode; }
static void headPosition(void* data, struct zwlr_output_head_v1* head, int32_t x, int32_t y)
{ (void)data; (void)head; (void)x; (void)y; }
static void headTransform(void* data, struct zwlr_output_head_v1* head, int32_t transform)
{ (void)data; (void)head; (void)transform; }
static void headScale(void* data, struct zwlr_output_head_v1* head, wl_fixed_t scale)
{ (void)data; (void)head; (void)scale; }
static void headFinished(void* data, struct zwlr_output_head_v1* head) { (void)data; (void)head; }
static const struct zwlr_output_head_v1_listener headListener = {
  .name = headName, .description = headDescription, .physical_size = headPhysicalSize, .mode = headMode,
  .enabled = headEnabled, .current_mode = headCurrentMode, .position = headPosition,
  .transform = headTransform, .scale = headScale, .finished = headFinished,
};

// --- manager ---
static void managerHead(void* data, struct zwlr_output_manager_v1* outputManager, struct zwlr_output_head_v1* head)
{
  (void)data; (void)outputManager;
  zwlr_output_head_v1_add_listener(head, &headListener, NULL);
  if(headCount < MAX_HEADS)
    heads[headCount++] = head;
}
static void managerDone(void* data, struct zwlr_output_manager_v1* outputManager, uint32_t serial)
{
  (void)data; (void)outputManager;
  configSerial = serial;
  configDone = true;
}
static void managerFinished(void* data, struct zwlr_output_manager_v1* outputManager)
{ (void)data; (void)outputManager; }
static const struct zwlr_output_manager_v1_listener managerListener = {
  .head = managerHead, .done = managerDone, .finished = managerFinished,
};

// --- the configuration's answer ---
static void configSucceeded(void* data, struct zwlr_output_configuration_v1* config)
{ (void)data; (void)config; applyResult = 1; }
static void configFailed(void* data, struct zwlr_output_configuration_v1* config)
{ (void)data; (void)config; applyResult = 0; }
static void configCancelled(void* data, struct zwlr_output_configuration_v1* config)
{ (void)data; (void)config; applyResult = 0; }
static const struct zwlr_output_configuration_v1_listener configListener = {
  .succeeded = configSucceeded, .failed = configFailed, .cancelled = configCancelled,
};

static void registryGlobal(void* data, struct wl_registry* registry, uint32_t name, const char* interface,
    uint32_t version)
{
  (void)data; (void)version;
  if(strcmp(interface, zwlr_output_manager_v1_interface.name) == 0)
    manager = wl_registry_bind(registry, name, &zwlr_output_manager_v1_interface, 1);
}
static void registryGlobalRemove(void* data, struct wl_registry* registry, uint32_t name)
{ (void)data; (void)registry; (void)name; }
static const struct wl_registry_listener registryListener = {
  .global = registryGlobal, .global_remove = registryGlobalRemove,
};

int main(int argc, char* argv[])
{
  if(argc != 3) {
    fprintf(stderr, "usage: agent-output WIDTH HEIGHT\n");
    return 2;
  }
  const int width = atoi(argv[1]);
  const int height = atoi(argv[2]);
  if(width <= 0 || height <= 0) {
    fprintf(stderr, "agent-output: bad size %s x %s\n", argv[1], argv[2]);
    return 2;
  }

  struct wl_display* display = wl_display_connect(NULL);
  if(!display) {
    fprintf(stderr, "agent-output: cannot connect to the Wayland display\n");
    return 1;
  }
  struct wl_registry* registry = wl_display_get_registry(display);
  wl_registry_add_listener(registry, &registryListener, NULL);
  wl_display_roundtrip(display);
  if(!manager) {
    fprintf(stderr, "agent-output: the compositor has no zwlr_output_manager_v1\n");
    return 1;
  }
  zwlr_output_manager_v1_add_listener(manager, &managerListener, NULL);
  while(!configDone && wl_display_dispatch(display) != -1) {}
  if(headCount == 0) {
    fprintf(stderr, "agent-output: no outputs\n");
    return 1;
  }

  struct zwlr_output_configuration_v1* config = zwlr_output_manager_v1_create_configuration(manager, configSerial);
  zwlr_output_configuration_v1_add_listener(config, &configListener, NULL);
  for(int i = 0; i < headCount; ++i) {
    struct zwlr_output_configuration_head_v1* configHead = zwlr_output_configuration_v1_enable_head(config, heads[i]);
    zwlr_output_configuration_head_v1_set_custom_mode(configHead, width, height, 0);
    zwlr_output_configuration_head_v1_set_scale(configHead, wl_fixed_from_int(1));
  }
  zwlr_output_configuration_v1_apply(config);
  while(applyResult < 0 && wl_display_dispatch(display) != -1) {}
  wl_display_disconnect(display);
  if(applyResult != 1) {
    fprintf(stderr, "agent-output: the compositor refused %d x %d\n", width, height);
    return 1;
  }
  return 0;
}
