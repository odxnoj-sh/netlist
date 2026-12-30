# netlist

netlist is a small operating system for 64-bit PCs, written from scratch in C.
It has its own kernel, wm, text editor, C compiler and web browser. All of
it is one file, about 350 KB.

![netlist running in QEMU](screenshot.png)

## Wires

There are no files. Texts, numbers and programs have names, and a name is a
wire: programs read it and write to it. When it changes, every program that
reads it gets the new value.

    open hello.c
    run hello.c

The first line opens `hello.c` in the editor. Write some C there, and the second
line compiles and runs it.

    wire half = mouse.x / 2
    open half

Now `half` follows the mouse, and its window shows it as a graph. The small
window in the corner shows which programs are talking to each other.

The names you make are saved on the disk. After a restart they are still there,
and so are your windows.

## Run

You need gcc, make, sfdisk and QEMU.


'git clone https://github.com/odxnoj-sh/netlist
    cd netlist
    make run'

Type `open help` to see what you can do. A right click on the desktop shows all
programs. 64 MB of memory is enough.

`make test` starts it in QEMU many times and checks that everything works.

## Install

Make an empty disk and start netlist with it:

    truncate -s 128M hd
    make run DISK=hd

Then just type install in netlist.
It will guide you.

After that the disk starts on its own:

    qemu-system-x86_64 -accel kvm -bios OVMF.fd -nic user,model=e1000 -rtc base=localtime \
        -drive if=none,id=hd,format=raw,file=hd -device nvme,serial=hd,drive=hd

## What it can't do

- Disks have to be NVMe. It doesn't see SATA or USB disks.
- The keyboard and mouse have to be PS/2.
- The network needs an Intel e1000 card and a cable. There is no wifi.
- The browser has no https, no CSS and no JavaScript(its never gonna have JavaScript bcs i hate it). It opens http and gopher
  pages, and the search is wiby.me.
- There is no sound.
- There are no users or passwords. Every program can read every name.
