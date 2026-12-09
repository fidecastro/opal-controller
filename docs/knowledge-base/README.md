# Opal C1 firmware: knowledge base

How the Opal C1 camera's firmware works, as far as it has been worked out:
what is on its flash, how it boots, what it shows on USB, how a host talks
to it, and the rules for running it from RAM with a control channel
("hybrid mode"). `opalctl` is built on what is written here.

Everything was established on one camera (firmware 4.10) and from publicly
available sources. The camera's flash was never modified; every experiment
booted firmware into RAM only.

**If you only want to use the camera**, you do not need these pages: start
with [GETTING-THE-FIRMWARE.md](../GETTING-THE-FIRMWARE.md).

## How to read it

The pages were written in two passes, and it matters which you are reading:

- **Pages 01 to 10** are the original study (November 2026): the structure
  of the firmware and a first working hybrid session. Their descriptions of
  structure have held. Some of their operating advice has not.
- **Pages 11 to 13** came from building and running the controller. They
  are later and measured on many more sessions. **Where they disagree with
  an earlier page, they are right**, and the earlier page says so at the
  spot.

| Page | Contents | Read it when |
|------|----------|--------------|
| [01 – Platform overview](01-overview.md) | Hardware, processors, what "the firmware" consists of | you are new to the camera |
| [02 – Flash layout](02-flash-layout.md) | The firmware package on the flash: sections, checksums, the shipped graph | you want to know what `opalctl extract` reads |
| [03 – Boot chain & USB personalities](03-boot-and-usb.md) | The bootloader, the USB faces, how to switch between them | `opalctl status` says something you do not understand |
| [04 – Runtime architecture](04-runtime-architecture.md) | The nodes inside the firmware and how a graph is built | you want to change the graph |
| [05 – Host protocol & versioning](05-host-protocol.md) | How a host talks to the firmware, and the one host library version that works | the build puzzles you |
| [06 – Serialization format](06-serialization.md) | The binary encoding of node properties, with a decoder table | you need to read a property block |
| [07 – Hybrid mode](07-hybrid-mode.md) | The first working configuration and its rules | you want the idea; for the rules in force, read 11 |
| [08 – Failure modes & recovery](08-failure-modes.md) | Every way it has failed: signature, cause, fix | something went wrong |
| [09 – Node & struct reference](09-node-reference.md) | Property layouts, decoded values, GPIO tables | you are editing a node's properties |
| [10 – Toolchain & references](10-references.md) | Exact versions and sources | you are reproducing the work |
| [11 – Findings from building the controller](11-controller-findings.md) | The measured rules: settling, resting, the microphone, the graph, the watchdog, autofocus | you want the measurement behind a rule |
| [12 – What counts, and the record so far](12-field-record.md) | How the controller is judged against the stock software, and how it has held up | you want to know whether it works |
| [13 – Starting and stopping the video](13-starting-and-stopping.md) | The four ways a stream start or stop goes wrong, what prevents each, and how sure that is | you write a program that opens the camera, or want the short version of page 11's last items |

## Words used throughout

| Word | Meaning |
|------|---------|
| stored firmware, flash mode | the firmware as the camera starts it by itself from its flash (USB id `03e7:f63d`) |
| RAM boot | a host sending a firmware image to the bootloader, which runs it from memory; gone at the next power cycle |
| hybrid mode | the camera's own firmware, RAM-booted, so that its video, its microphone and a host control channel all work at once |
| graph, pipeline | the list of processing nodes and connections the firmware is told to build |
| shipped graph | the graph stored on the camera, which the stored firmware builds for itself |
| host | the computer the camera is plugged into |
| XLink | Luxonis's transport between host and firmware, used for the control channel |
| depthai | Luxonis's software platform: the firmware family and the host library |
| settle | the wait the firmware needs after a boot before it may be asked to stream |

## Status of the statements

Statements are measured on the camera unless marked otherwise
(`read from image`, `inferred`, `not established`).
