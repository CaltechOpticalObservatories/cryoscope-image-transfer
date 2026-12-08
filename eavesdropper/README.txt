================================================================================
REFERENCE EAVESDROPPER
================================================================================

The behaviour an eavesdropper must implement to receive images from the
Cryoscope pipeline. Supplied to anyone building one, and used to verify the
pipeline end to end.

Nothing here runs on cryocontrol, concordia1 or concordia2. setup.sh does not
read this directory. An eavesdropper's absence, failure or misbehaviour cannot
affect the pipeline.

    eavesdrop.sh   joins the multicast group and acts on announcements
    sweep.sh       lists the server every 30 seconds, fetches what is missing


TWO MODES

eavesdrop.sh has a FETCH setting near the top of the file.

    FETCH=1   notification and image. Run sweep.sh alongside it. Both are
              needed: eavesdrop.sh delivers an image within a second of it
              arriving, sweep.sh covers dropped datagrams, time spent powered
              off, and every image delivered by a fallback path, none of which
              announce.

    FETCH=0   notification only. Reports each completed exposure and writes
              nothing to disk. Do not run sweep.sh, which fetches
              unconditionally and would defeat the mode.

Notification-only is also the faster path. IMAGE_COMPLETE is emitted by the
acquisition computer on rename and arrives without traversing the transfer, in
a few milliseconds. IMAGE_AVAILABLE waits for the file to reach a data computer
first.

LAYOUT

The announced name is a path relative to the image root directory, such as
20260828/img_0001.fits, because the acquisition computer writes into dated
directories. LAYOUT decides how that is stored locally.

    mirror   reproduce the path under DEST. The default. Cannot lose an image.

    flat     write the bare filename into DEST. Simpler for a consumer that
             only wants the newest frame. Two nights that reuse a filename
             collide; both scripts refuse to overwrite and report it once,
             so the older image is kept and the loss is visible rather than
             silent.

Set LAYOUT and DEST identically in both scripts. If they disagree, neither sees
the other's files and every image is fetched twice.

Every setting in both scripts is read once at startup. Changing a mode, a
layout, an interface or a destination means editing the file and restarting the
script. Nothing is configurable while running.


REQUIREMENTS

    socat, curl
    For fetching only: the instrument machine names resolvable. There is no
    name service on the instrument LAN, so add them to /etc/hosts (on Windows,
    C:\Windows\System32\drivers\etc\hosts), with the addresses from site.conf:

        10.10.8.240  cryocontrol
        10.10.8.241  concordia1
        10.10.8.242  concordia2

    Each IMAGE_AVAILABLE carries a URL naming the serving machine, so the
    names are needed even when DATA in sweep.sh is an address.

    For fetching only: this machine's address listed in EAVESDROPPERS in
    site.conf, and setup.sh run on concordia1 and concordia2. Their firewalls
    refuse port 8080 to any address not listed. Keep the same site.conf on all
    three instrument machines; setup.sh installs whichever copy it is run
    with.
    On Windows, an inbound firewall rule for UDP 5555. It is blocked by
    default and the failure is silent.


RUNNING

    chmod 755 eavesdrop.sh sweep.sh

Set IFACE in eavesdrop.sh to the interface name on the instrument LAN, and
FETCH to the mode wanted. For fetching, set LAYOUT and DEST the same in both
scripts, and DATA in sweep.sh to the machine currently serving.

Neither script detaches or restarts itself. Each runs in the foreground,
printing one line per notification or fetch, until it is killed or, for
eavesdrop.sh, until socat exits. socat exits at once if IFACE names no local
interface, which includes one not yet up at boot.

Fetching is two processes running at the same time:

    ./eavesdrop.sh
    ./sweep.sh

Notification only is one:

    ./eavesdrop.sh

Run each script once in the foreground before choosing how to keep it
running. A script that exits at once prints its error there; under systemd the
same failure is a restart every five seconds and no files.

How to keep them running depends on how long they must run:

    terminals   One per script. For a test. Both stop when the terminal
                closes or the ssh session drops.

    tmux        One window per script: start tmux, run a script, Ctrl-b c
                for the next window, Ctrl-b d to detach, tmux attach to look.
                For an observing night on a machine reached over ssh.
                Survives a dropped connection but not a reboot, and a script
                that exits stays stopped.

    systemd     One unit per script. For an eavesdropper that runs whenever
                the machine is up: started at boot, restarted on exit, output
                in the journal.

For systemd, create /etc/systemd/system/eavesdrop.service, changing User and
the path in ExecStart to the account that runs it and where the script is:

    [Unit]
    Description=Reference eavesdropper, notified path
    After=network-online.target
    Wants=network-online.target

    [Service]
    Type=simple
    User=user
    ExecStart=/home/user/Software/image-transfer/eavesdropper/eavesdrop.sh
    Restart=always
    RestartSec=5

    [Install]
    WantedBy=multi-user.target

and sweep.service the same, naming sweep.sh and the reconciliation path.
Then:

    sudo systemctl daemon-reload
    sudo systemctl enable --now eavesdrop sweep     (fetching)
    sudo systemctl enable --now eavesdrop           (notification only)
    journalctl -u eavesdrop -u sweep -f

Under systemd the mode is set by which units are enabled as well as by FETCH.
Going to notification only means sudo systemctl disable --now sweep, or sweep
keeps fetching. An edit to either script takes effect only after sudo
systemctl restart on its unit.

Images land in DEST, which is ~/images unless changed. Both scripts must be
edited if DEST moves.


WIRE PROTOCOL

Two message types on 239.192.1.1 port 5555, single-line ASCII, newline
terminated:

    IMAGE_COMPLETE   filename  unix-time-with-milliseconds
    IMAGE_AVAILABLE  filename  URL

IMAGE_COMPLETE means an exposure finished on the acquisition computer. Nothing
is fetchable yet; act on it only for notification.

IMAGE_AVAILABLE means the file is readable at the URL given in the datagram.
Fetch from that URL. Do not construct one: the URL names whichever machine is
serving, so fetches follow a failover with no reconfiguration.

The name field is a path relative to the image root directory, not a bare
filename. It contains a dated directory, for example 20260828/img_0001.fits. It
is one whitespace-free token, so a parser that splits the line on spaces is not
affected. Treat a name that's absolute or contains .. as hostile and discard it.

Ignore unknown message types rather than treating them as errors.

Write to a temporary name and rename on completion, so that anything watching
the destination directory sees only complete files.

Never contact the acquisition computer. Reads go to a data computer or nowhere.


ON FAILOVER

Notified fetches follow automatically. The sweep is pinned to a configured
address and must be repointed by hand.

================================================================================
