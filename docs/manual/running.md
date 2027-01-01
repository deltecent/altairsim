# Running it

`altairsim` is one program file. You do not install it. Unpack the package, and run the program
from a terminal.

## Get the package

Download the package for your computer from https://altairsim.com:

| Computer | File |
|---|---|
| Mac with Apple silicon (M1 or later) | `altairsim-X.Y.Z-macos-arm64.tar.gz` |
| Mac with an Intel processor | `altairsim-X.Y.Z-macos-x86_64.tar.gz` |
| Linux on x86-64 | `altairsim-X.Y.Z-linux-x86_64.tar.gz` |
| Windows 10 or later on x86-64 | `altairsim-X.Y.Z-windows-x86_64.zip` |

`X.Y.Z` is the version number. The file holds one folder with the same name as the file. This
folder is the **package folder**.

On **macOS** and **Linux**, open a terminal in the folder that has the download. Type these two
commands, with the name of the file that you downloaded:

```
$ tar -xzf altairsim-X.Y.Z-macos-arm64.tar.gz
$ cd altairsim-X.Y.Z-macos-arm64
```

On a Mac, a double-click on the file in Finder also unpacks it. If your browser unpacked the
file already, type only the `cd` command.

On **Windows**:

1. Right-click the `.zip` file, and select **Extract All**.
2. Open the folder `altairsim-X.Y.Z-windows-x86_64` that has `altairsim.exe` in it. **Extract
   All** can put this folder in a second folder with the same name.
3. Click the address bar of the folder window.
4. Type `cmd`, and press Enter. A Command Prompt opens in the folder.

The Windows commands in this manual are for the Command Prompt. In PowerShell, type
`.\altairsim.exe` in place of `altairsim.exe`.

## Start the program

In the package folder, type:

```
$ ./altairsim
AltairSim X.Y.Z -- 8080, full speed.
machine: default.  HELP for commands.
altairsim>
```

On **Windows**, the program is `altairsim.exe`:

```
> altairsim.exe
```

The `altairsim>` prompt is **the monitor**. The machine has power, but it is stopped. No program
runs until you start one.

## Run it from any folder

This step is optional. The program is one file, and it needs no other file from the package.
Copy the program to a folder on your `PATH`, and you can type `altairsim` in any folder.

On **macOS** and **Linux**, there are two folders to choose from. Type the commands in the
package folder.

- **`/usr/local/bin`** is for every user on the computer, and needs an administrator password:

  ```
  $ sudo mkdir -p /usr/local/bin
  $ sudo cp altairsim /usr/local/bin/
  $ altairsim --version
  ```

  `/usr/local/bin` is on the `PATH` of macOS and of most Linux systems. A new Mac does not have
  this folder, so the `mkdir` command makes it.

- **`~/.local/bin`** is for your account only, and does not need `sudo`:

  ```
  $ mkdir -p ~/.local/bin
  $ cp altairsim ~/.local/bin/
  ```

  Many Linux systems, such as Ubuntu and Fedora, put `~/.local/bin` on the `PATH`. On Ubuntu,
  log out and log in again after you make the folder. macOS does not put this folder on the
  `PATH`. On a Mac, type this command once, and then open a new terminal:

  ```
  $ echo 'export PATH="$HOME/.local/bin:$PATH"' >> ~/.zprofile
  ```

  Type `altairsim --version` to check that the shell finds the program.

On **Windows**:

1. Copy `altairsim.exe` to a folder that you keep, for example `C:\altairsim`.
2. Open **Edit environment variables for your account** from the Start menu.
3. Select `Path`, and click **Edit**.
4. Click **New**, and type the name of the folder.
5. Click **OK** in each window.
6. Open a new Command Prompt, and type `altairsim --version`.

The examples stay in the package folder. Give their path when you start one.

**Many commands in this manual start with `altairsim`.** If you did not copy the program to a folder
on your `PATH`, type the commands in the package folder. Type `./altairsim` in place of `altairsim`
on macOS and Linux, and `altairsim.exe` on Windows.

## macOS: the first run

The macOS program is signed with a Developer ID, and Apple has checked it (notarized it). When
you start it from a terminal, macOS starts it with no message, also when you got the package
with a browser. Do not double-click `altairsim` in Finder. macOS refuses a double-click on the
program, even when the Mac is online.

The first time that you start a new copy, macOS asks Apple about the program. This check needs
the internet. If the Mac is offline, macOS can refuse to start the program. The chapter
*Troubleshooting* tells you what to do.

## Getting help, and getting out

| Type | To |
|---|---|
| `HELP` | list every command |
| `HELP DUMP` | show the usage and examples for one command |
| `Ctrl-E` | stop a guest that runs, and get the `altairsim>` prompt |
| `QUIT` | leave the program |

**`HELP` and `QUIT` work at the `altairsim>` prompt.** While a guest runs, it gets every key that you
type, except `Ctrl-E`. Press `Ctrl-E` first, and then type `QUIT`.

**There is no `EXIT` command.** Type `QUIT`, or only `Q`.

You can type a short form of a command. `HELP` shows each command with brackets, for example
`D[UMP]`, `DE[POSIT]` and `RES[ET]`. The part before the bracket is the short form. You can type
the short form, the full name, or any length between them.

**Commands are not case-sensitive.** Board names, board types, settings and their values are
not case-sensitive either. The same is true for endpoints such as `socket:2323` and for
command-line options such as `--mcp`. A file name, a host name and a serial device keep their
case. This manual writes commands in capitals because they are easier to read.

## Which machine you get

When you run `altairsim` with no arguments, you get the machine called `default`. It is a 64K
Altair with a console, a floppy disk controller and a boot PROM. If the folder that you are in
has a file called `altairsim.toml`, you get that machine instead.

To get a different machine, give its name or its file:

```
$ altairsim examples/cpm/cpm22-buffered.toml     a machine file: this one boots CP/M
$ altairsim basic4k                     a BUILT-IN machine, by name
$ altairsim --list                      what the built-in names are
```

A **built-in** machine is a machine file that is stored in the program. It uses the same format
as the machine files in `examples/`. To see what is in a built-in machine, load it and look:

```
$ altairsim basic4k -x BOARDS
```

To get a built-in machine as a file that you can edit, type `CONFIG SAVE mine.toml`. This
command writes the machine that you are running to a file. Type `altairsim mine.toml` to start the
same machine from that file.

The machines chapter describes every command-line option. It also tells you how `altairsim`
decides if a word is the name of a built-in machine or the name of a file.
