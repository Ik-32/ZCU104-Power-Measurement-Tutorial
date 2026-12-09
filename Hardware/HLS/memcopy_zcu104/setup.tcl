set src [file dirname [file normalize [info script]]]
open_project [file join $src build_zcu104]
set_top memcopy_accel
add_files [file join $src memcopy_accel.cpp]
add_files -tb [file join $src memcopy_accel_test.cpp]
add_files -tb [file join $src memcopy_accel_tb_data.h]
open_solution solution1 -flow_target vivado
set_part {xczu7ev-ffvc1156-2-e}
create_clock -period 10 -name default
config_interface -m_axi_addr64=true
