ENTRY(loop_hook)
fw_parser    = 0x0800BF85;
fw_sysex_set = 0x08004349;
fw_recall    = 0x08008E51;
fw_tx        = 0x0800BE2D;
fw_step_note = 0x08009571;
fw_step_on   = 0x08009665;
g50_0  = 0x08009541; g50_2 = 0x080095A5; g50_3 = 0x08009559; g50_4 = 0x0800954D;
g50_5  = 0x0800958D; g50_6 = 0x08009565; g50_7 = 0x08009599; g50_8 = 0x08009529;
fw_init_last = 0x0800B459; fw_sync_get = 0x08003129; fw_sync_set = 0x080033D1;
fw_led_for_button = 0x08006C69; fw_led_set = 0x08006DD9; fw_leds_clear = 0x0800255D;
fw_realtime = 0x08002FF9; fw_restart_task = 0x08009685; fw_transport = 0x08002F71;
fw_rt_forward = 0x0800786D; fw_ticks_per_step = 0x0800B6F1; fw_set_tps = 0x0800343D;
fw_set_period = 0x08003405; fw_set_pos = 0x08003421;
fw_event = 0x0800B47D; fw_panel_recall = 0x0800B531; fw_dir_map = 0x0800B5F9;
fw_seq_ptr = 0x0800B5DD; fw_led_msg = 0x0800923D; fw_chan_knob = 0x08006B2D;
g50_9  = 0x08009535; g50_12 = 0x0800951D; g50_ab = 0x080095B1;
SECTIONS {
  .hook7 0x08005C98 : { KEEP(*(.hook7)) }
  .tramp 0x0800A640 : { KEEP(*(.tramp)) }
  .hook2 0x0800B7E4 : { KEEP(*(.hook2)) }
  .hook4 0x0800B7F2 : { KEEP(*(.hook4)) }
  .hook  0x0800B816 : { KEEP(*(.hook)) }
  .hook8 0x0800B546 : { KEEP(*(.hook8)) }
  .hook6 0x0800BC88 : { KEEP(*(.hook6)) }
  .hook5 0x0800C282 : { KEEP(*(.hook5)) }
  .hook3 0x0800C484 : { KEEP(*(.hook3)) }
  .hook9 0x0800B7F6 : { KEEP(*(.hook9)) }
  /* v11: code reused from firmware the patch made dead. The power-on animation
     task (0x080088F4-0x08008ABF, its call at 0x0800B7F6 is replaced) ... */
  .text3 0x080088F4 : { *(.text.rotate_window) *(.text.chan_knob_hook) *(.text.do_jump) }
  ASSERT(. <= 0x08008AC0, "patch code overruns the old animation task")
  /* ... and the stock USB unpacker after its trampoline (0x0800A644-0x0800A7BF;
     its only callers, 0x08005100 and 0x08005136, call 0x0800A640) */
  .text2 0x0800A644 : { *(.text.boot_hook) *(.text.boot_led_service) *(.text.g50) *(.text.dir_map_hook) }
  ASSERT(. <= 0x0800A7C0, "patch code overruns the old USB unpacker")
  .text  0x0800CA60 : { *(.text*) *(.rodata*) }
  ASSERT(. <= 0x0800D7FE, "patch code overlaps the image checksum")
  /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment) *(.data*) *(.bss*) }
}
