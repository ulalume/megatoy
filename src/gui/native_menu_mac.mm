#include "gui/native_menu.hpp"

#include <AppKit/AppKit.h>

#include <string>
#include <utility>

namespace {

ui::native_menu::Hooks &hooks() {
  static ui::native_menu::Hooks value;
  return value;
}

/// A label as ImGui takes it, without the ID after "##".
NSString *menu_title(const std::string &label) {
  const auto id = label.find("##");
  const std::string shown = id == std::string::npos ? label : label.substr(0, id);
  return [NSString stringWithUTF8String:shown.c_str()];
}

/// "Cmd+Shift+S" as a key and the modifiers held with it.
void set_shortcut(NSMenuItem *item, const std::string &shortcut) {
  if (shortcut.empty()) {
    return;
  }
  NSEventModifierFlags modifiers = 0;
  std::string key;
  std::size_t start = 0;
  while (start <= shortcut.size()) {
    const auto end = shortcut.find('+', start);
    const std::string part = shortcut.substr(
        start, end == std::string::npos ? std::string::npos : end - start);
    if (end == std::string::npos) {
      key = part;
      break;
    }
    if (part == "Cmd") {
      modifiers |= NSEventModifierFlagCommand;
    } else if (part == "Shift") {
      modifiers |= NSEventModifierFlagShift;
    } else if (part == "Alt" || part == "Option") {
      modifiers |= NSEventModifierFlagOption;
    } else if (part == "Ctrl") {
      modifiers |= NSEventModifierFlagControl;
    }
    start = end + 1;
  }
  if (key.empty()) {
    return;
  }
  NSString *equivalent = [[NSString stringWithUTF8String:key.c_str()]
      lowercaseString];
  [item setKeyEquivalent:equivalent];
  [item setKeyEquivalentModifierMask:modifiers];
}

} // namespace

@interface MegatoyMenuTarget : NSObject <NSMenuDelegate>
@property(nonatomic, strong) NSMutableArray<NSMenu *> *menus;
@end

@implementation MegatoyMenuTarget

- (void)fill:(NSMenu *)menu rows:(const ui::MenuRows &)rows {
  [menu removeAllItems];
  [menu setAutoenablesItems:NO];
  [menu setDelegate:self];
  for (const auto &row : rows) {
    if (row.separator) {
      [menu addItem:[NSMenuItem separatorItem]];
      continue;
    }
    NSMenuItem *item = [[NSMenuItem alloc] initWithTitle:menu_title(row.label)
                                                  action:nil
                                           keyEquivalent:@""];
    [item setEnabled:row.enabled];
    if (!row.enabled && !row.hint.empty()) {
      [item setToolTip:[NSString stringWithUTF8String:row.hint.c_str()]];
    }
    if (row.submenu) {
      NSMenu *submenu = [[NSMenu alloc] initWithTitle:[item title]];
      [self fill:submenu rows:row.rows];
      [item setSubmenu:submenu];
    } else {
      [item setTarget:self];
      [item setAction:@selector(choose:)];
      const auto action = row.action;
      [item setRepresentedObject:[^{
              hooks().chosen(action);
            } copy]];
      [item setState:row.checked ? NSControlStateValueOn
                                 : NSControlStateValueOff];
      set_shortcut(item, row.shortcut);
    }
    [menu addItem:item];
  }
}

- (void)menuNeedsUpdate:(NSMenu *)menu {
  const NSUInteger index = [self.menus indexOfObjectIdenticalTo:menu];
  if (index != NSNotFound) {
    [self fill:menu rows:hooks().menus[index].rows()];
  }
}

// The shortcuts shown are the app's own, which it reads from the keys as
// they reach the window.
- (BOOL)menuHasKeyEquivalent:(NSMenu *)menu
                    forEvent:(NSEvent *)event
                      target:(id *)target
                      action:(SEL *)action {
  return NO;
}

- (void)choose:(NSMenuItem *)item {
  void (^choice)(void) = [item representedObject];
  choice();
}

- (void)about:(id)sender {
  hooks().chosen(hooks().about);
}

- (void)changeLog:(id)sender {
  hooks().chosen(hooks().change_log);
}

- (void)settings:(id)sender {
  hooks().chosen(hooks().settings);
}

@end

namespace ui::native_menu {

bool available() { return true; }

void install(Hooks given) {
  static MegatoyMenuTarget *target = nil;
  if (target != nil) {
    return;
  }
  hooks() = std::move(given);
  @autoreleasepool {
    target = [[MegatoyMenuTarget alloc] init];
    target.menus = [NSMutableArray array];
    NSMenu *bar = [NSApp mainMenu];
    if (bar == nil) {
      return;
    }

    // The app's menu: its About shows the app's own, followed by the change
    // log, and its Settings the app's own too.
    NSMenu *app_menu = [[bar itemAtIndex:0] submenu];
    for (NSMenuItem *item in [app_menu itemArray]) {
      if ([item action] == @selector(orderFrontStandardAboutPanel:)) {
        [item setTarget:target];
        [item setAction:@selector(about:)];
        NSMenuItem *log = [[NSMenuItem alloc] initWithTitle:@"Change Log…"
                                                     action:@selector(changeLog:)
                                              keyEquivalent:@""];
        [log setTarget:target];
        [app_menu insertItem:log atIndex:[app_menu indexOfItem:item] + 1];
      } else if ([[item keyEquivalent] isEqualToString:@","]) {
        [item setTitle:@"Settings…"];
        [item setTarget:target];
        [item setAction:@selector(settings:)];
      }
    }

    // The app's menus go before the Window menu.
    NSInteger at = [bar numberOfItems];
    if (NSMenu *window_menu = [NSApp windowsMenu]) {
      const NSInteger window_at = [bar indexOfItemWithSubmenu:window_menu];
      if (window_at >= 0) {
        at = window_at;
      }
    }
    for (const auto &entry : hooks().menus) {
      NSString *name = [NSString stringWithUTF8String:entry.title.c_str()];
      NSMenu *menu = [[NSMenu alloc] initWithTitle:name];
      [menu setDelegate:target];
      [target.menus addObject:menu];
      NSMenuItem *item = [[NSMenuItem alloc] initWithTitle:name
                                                    action:nil
                                             keyEquivalent:@""];
      [item setSubmenu:menu];
      [bar insertItem:item atIndex:at++];
    }
  }
}

void release_close_window_shortcut() {
  @autoreleasepool {
    for (NSMenuItem *item in [[NSApp windowsMenu] itemArray]) {
      if ([item action] == @selector(performClose:)) {
        [item setKeyEquivalent:@""];
      }
    }
  }
}

} // namespace ui::native_menu
