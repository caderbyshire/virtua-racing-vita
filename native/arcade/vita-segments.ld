/* vita-elf-create appends module metadata to the executable segment. */
SECTIONS { . = . + 0x1000; }
INSERT AFTER .eh_frame;
