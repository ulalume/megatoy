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

- (void)fill:(NSMenu *)menu
        rows:(const std::vector<ui::native_menu::Item> &)rows
        menu:(std::size_t)index
        path:(NSArray<NSNumber *> *)path {
  [menu removeAllItems];
  [menu setAutoenablesItems:NO];
  [menu setDelegate:self];
  for (std::size_t i = 0; i < rows.size(); ++i) {
    const auto &row = rows[i];
    if (row.separator) {
      [menu addItem:[NSMenuItem separatorItem]];
      continue;
    }
    NSArray<NSNumber *> *here = [path arrayByAddingObject:@(i)];
    NSMenuItem *item = [[NSMenuItem alloc] initWithTitle:menu_title(row.label)
                                                  action:nil
                                           keyEquivalent:@""];
    [item setEnabled:row.enabled];
    if (!row.hint.empty()) {
      [item setToolTip:[NSString stringWithUTF8String:row.hint.c_str()]];
    }
    if (row.is_menu) {
      NSMenu *submenu = [[NSMenu alloc] initWithTitle:[item title]];
      [self fill:submenu rows:row.children menu:index path:here];
      [item setSubmenu:submenu];
    } else {
      [item setTarget:self];
      [item setAction:@selector(choose:)];
      [item setTag:static_cast<NSInteger>(index)];
      [item setRepresentedObject:here];
      [item setState:row.checked ? NSControlStateValueOn
                                 : NSControlStateValueOff];
      set_shortcut(item, row.shortcut);
    }
    [menu addItem:item];
  }
}

- (void)menuNeedsUpdate:(NSMenu *)menu {
  const NSUInteger index = [self.menus indexOfObjectIdenticalTo:menu];
  if (index == NSNotFound || !hooks().rows) {
    return;
  }
  [self fill:menu rows:hooks().rows(index) menu:index path:@[]];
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
  if (!hooks().chosen) {
    return;
  }
  ui::native_menu::Path path;
  for (NSNumber *step in static_cast<NSArray<NSNumber *> *>(
           [item representedObject])) {
    path.push_back(static_cast<std::size_t>([step unsignedIntegerValue]));
  }
  hooks().chosen(static_cast<std::size_t>([item tag]), path);
}

- (void)about:(id)sender {
  if (hooks().about) {
    hooks().about();
  }
}

- (void)changeLog:(id)sender {
  if (hooks().change_log) {
    hooks().change_log();
  }
}

- (void)settings:(id)sender {
  if (hooks().settings) {
    hooks().settings();
  }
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
    // log, and Settings opens the preferences.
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
    for (const auto &title : hooks().titles) {
      NSString *name = [NSString stringWithUTF8String:title.c_str()];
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

} // namespace ui::native_menu
