# ApexOS 2.0

**An experimental operating system built with C++.**

ApexOS is an operating system project focused on low-level programming, kernel development, graphical interfaces, hardware support, and command-line environments.

This project is a fork of the original ApexOS by **parge-dev**, continued and developed by **XTEct-dev**.

---

## Current Release

| Information | Details |
|---|---|
| OS Name | ApexOS |
| Version | 2.0 |
| Architecture | x86_64 |
| Kernel Language | C++ |
| Bootloader | Limine |
| Desktop Environment | TriUI |
| Release Status | Released |

---

## Features

### Core System
- Custom C++ operating system kernel
- Limine bootloader support
- Keyboard input
- Command-line shell
- Custom username support
- Built-in commands
- System information commands
- Virtual file commands
- Reboot command
- Shutdown command

### TriUI Desktop Environment

ApexOS 2.0 includes TriUI, a graphical desktop environment.

- Graphical desktop
- Mouse support
- Multiple independent windows
- Window dragging
- Window resizing
- Window close buttons
- Desktop icons
- Taskbar
- Start menu
- Built-in terminal window
- Windows-style desktop interface

---

## Built-in Commands

| Command | Description |
|---|---|
| `help` | Display available commands |
| `clear` | Clear the screen |
| `cls` | Clear the screen |
| `about` | Display information about ApexOS |
| `version` | Display the OS version |
| `ver` | Display the OS version |
| `name` | Change the username |
| `whoami` | Display the current username |
| `echo` | Display text |
| `banner` | Display the ApexOS banner |
| `ls` | List virtual files |
| `cat` | Display virtual file contents |
| `pwd` | Display the current directory |
| `uname` | Display system information |
| `motd` | Display the message of the day |
| `credits` | Display project credits |
| `dev` | Access developer tools |
| `triui` | Launch the TriUI desktop |
| `reboot` | Restart ApexOS |
| `shutdown` | Shut down ApexOS |

### Developer Commands

ApexOS includes developer tools for testing and system development.

Run:

```bash
dev help
```

---

## Planned Features

### Hardware & Input Support
- ACPI hardware discovery
- I2C controller support
- HID over I2C support
- Built-in laptop touchpad support
- Improved mouse and pointer support
- Touchpad gestures
- Additional hardware drivers

### Application Support
- HTML application support
- HTML renderer
- CSS support
- JavaScript runtime
- Python interpreter
- Python GUI application API
- Application launcher

### System Improvements
- Memory management
- Kernel heap allocator
- Filesystem support
- Disk storage support
- Improved hardware compatibility
- Better device management

### TriUI Improvements
- More desktop applications
- Improved window management
- Desktop customization
- Application icons
- Better graphics rendering

---

## Tested Environment

### Build Environment

| Specification | Details |
|---|---|
| Operating System | Debian GNU/Linux 13 |
| Architecture | x86_64 |
| Compiler Language | C++ |
| Build System | GNU Make |
| Bootloader | Limine |

### Virtual Machine

| Specification | Details |
|---|---|
| Virtualization Software | QEMU |
| Architecture | x86_64 |
| Allocated RAM | 512 MB |
| Boot Media | ApexOS ISO |
| Bootloader | Limine |

### Testing Notes

- Built using Debian GNU/Linux 13.
- Tested using QEMU.
- Tested with 512 MB of virtual RAM.
- Booted using the Limine bootloader.

These are tested configurations, not minimum system requirements.

---

## Building ApexOS

### Requirements

- C++ compiler
- GNU Make
- xorriso
- QEMU (optional, for testing)

### Download ApexOS

1. Visit the [ApexOS GitHub repository](https://github.com/XTEct-dev/apexOS).
2. Click the green **Code** button.
3. Select **Download ZIP**.
4. Extract the downloaded ZIP.
5. Open a terminal in the extracted ApexOS directory.

### Build ApexOS

Run:

```bash
make -j2 all
```

The build should generate:

```text
apex.iso
```

### Run in QEMU

To test ApexOS in QEMU, run:

```bash
qemu-system-x86_64 -cdrom apex.iso -m 512M -boot d
```

---

## Project Status

ApexOS 2.0 has been released.

Development continues with additional features, hardware support, desktop improvements, and application capabilities planned for future updates.

ApexOS is an experimental operating system. Some features may be incomplete or behave differently depending on the hardware or virtual machine.

---

## Credits

| Role | Credit |
|---|---|
| Current Developer | XTEct-dev |
| Original Developer | parge-dev |
| Bootloader | Limine |
| Kernel Language | C++ |
| Desktop Environment | TriUI |
| Project | ApexOS |

### Original Project

https://github.com/parge-dev/ApexOS

### Maintained Fork

https://github.com/XTEct-dev/apexOS

---

**ApexOS 2.0 — Developed and maintained by XTEct-dev.**

Thanks for checking out ApexOS!
