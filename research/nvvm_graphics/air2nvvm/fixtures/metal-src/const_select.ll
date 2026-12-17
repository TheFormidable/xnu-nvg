; const_select: a select (and a phi) between GEPs of two constant (addrspace 2) tables, and a select between a
; table and a constant buffer, the shape of a BC1 encoder's (cond ? tableA : tableB)[idx] lookup. air2nvvm moves each
; table to a private copy; every pointer derived from it must follow (No Man's Sky, 17-dic: "Select values must have
; same type as select instruction"). Own reproducer, written by hand; check with check_const_select.sh.
source_filename = "const_select.metal"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64-apple-macosx15.8.0"

@tA = internal addrspace(2) constant [256 x i32] [i32 1, i32 4, i32 7, i32 10, i32 13, i32 16, i32 19, i32 22, i32 25, i32 28, i32 31, i32 34, i32 37, i32 40, i32 43, i32 46, i32 49, i32 52, i32 55, i32 58, i32 61, i32 64, i32 67, i32 70, i32 73, i32 76, i32 79, i32 82, i32 85, i32 88, i32 91, i32 94, i32 97, i32 100, i32 103, i32 106, i32 109, i32 112, i32 115, i32 118, i32 121, i32 124, i32 127, i32 130, i32 133, i32 136, i32 139, i32 142, i32 145, i32 148, i32 151, i32 154, i32 157, i32 160, i32 163, i32 166, i32 169, i32 172, i32 175, i32 178, i32 181, i32 184, i32 187, i32 190, i32 193, i32 196, i32 199, i32 202, i32 205, i32 208, i32 211, i32 214, i32 217, i32 220, i32 223, i32 226, i32 229, i32 232, i32 235, i32 238, i32 241, i32 244, i32 247, i32 250, i32 253, i32 256, i32 259, i32 262, i32 265, i32 268, i32 271, i32 274, i32 277, i32 280, i32 283, i32 286, i32 289, i32 292, i32 295, i32 298, i32 301, i32 304, i32 307, i32 310, i32 313, i32 316, i32 319, i32 322, i32 325, i32 328, i32 331, i32 334, i32 337, i32 340, i32 343, i32 346, i32 349, i32 352, i32 355, i32 358, i32 361, i32 364, i32 367, i32 370, i32 373, i32 376, i32 379, i32 382, i32 385, i32 388, i32 391, i32 394, i32 397, i32 400, i32 403, i32 406, i32 409, i32 412, i32 415, i32 418, i32 421, i32 424, i32 427, i32 430, i32 433, i32 436, i32 439, i32 442, i32 445, i32 448, i32 451, i32 454, i32 457, i32 460, i32 463, i32 466, i32 469, i32 472, i32 475, i32 478, i32 481, i32 484, i32 487, i32 490, i32 493, i32 496, i32 499, i32 502, i32 505, i32 508, i32 511, i32 514, i32 517, i32 520, i32 523, i32 526, i32 529, i32 532, i32 535, i32 538, i32 541, i32 544, i32 547, i32 550, i32 553, i32 556, i32 559, i32 562, i32 565, i32 568, i32 571, i32 574, i32 577, i32 580, i32 583, i32 586, i32 589, i32 592, i32 595, i32 598, i32 601, i32 604, i32 607, i32 610, i32 613, i32 616, i32 619, i32 622, i32 625, i32 628, i32 631, i32 634, i32 637, i32 640, i32 643, i32 646, i32 649, i32 652, i32 655, i32 658, i32 661, i32 664, i32 667, i32 670, i32 673, i32 676, i32 679, i32 682, i32 685, i32 688, i32 691, i32 694, i32 697, i32 700, i32 703, i32 706, i32 709, i32 712, i32 715, i32 718, i32 721, i32 724, i32 727, i32 730, i32 733, i32 736, i32 739, i32 742, i32 745, i32 748, i32 751, i32 754, i32 757, i32 760, i32 763, i32 766], align 4
@tB = internal addrspace(2) constant [256 x i32] [i32 2, i32 9, i32 16, i32 23, i32 30, i32 37, i32 44, i32 51, i32 58, i32 65, i32 72, i32 79, i32 86, i32 93, i32 100, i32 107, i32 114, i32 121, i32 128, i32 135, i32 142, i32 149, i32 156, i32 163, i32 170, i32 177, i32 184, i32 191, i32 198, i32 205, i32 212, i32 219, i32 226, i32 233, i32 240, i32 247, i32 254, i32 261, i32 268, i32 275, i32 282, i32 289, i32 296, i32 303, i32 310, i32 317, i32 324, i32 331, i32 338, i32 345, i32 352, i32 359, i32 366, i32 373, i32 380, i32 387, i32 394, i32 401, i32 408, i32 415, i32 422, i32 429, i32 436, i32 443, i32 450, i32 457, i32 464, i32 471, i32 478, i32 485, i32 492, i32 499, i32 506, i32 513, i32 520, i32 527, i32 534, i32 541, i32 548, i32 555, i32 562, i32 569, i32 576, i32 583, i32 590, i32 597, i32 604, i32 611, i32 618, i32 625, i32 632, i32 639, i32 646, i32 653, i32 660, i32 667, i32 674, i32 681, i32 688, i32 695, i32 702, i32 709, i32 716, i32 723, i32 730, i32 737, i32 744, i32 751, i32 758, i32 765, i32 772, i32 779, i32 786, i32 793, i32 800, i32 807, i32 814, i32 821, i32 828, i32 835, i32 842, i32 849, i32 856, i32 863, i32 870, i32 877, i32 884, i32 891, i32 898, i32 905, i32 912, i32 919, i32 926, i32 933, i32 940, i32 947, i32 954, i32 961, i32 968, i32 975, i32 982, i32 989, i32 996, i32 1003, i32 1010, i32 1017, i32 1024, i32 1031, i32 1038, i32 1045, i32 1052, i32 1059, i32 1066, i32 1073, i32 1080, i32 1087, i32 1094, i32 1101, i32 1108, i32 1115, i32 1122, i32 1129, i32 1136, i32 1143, i32 1150, i32 1157, i32 1164, i32 1171, i32 1178, i32 1185, i32 1192, i32 1199, i32 1206, i32 1213, i32 1220, i32 1227, i32 1234, i32 1241, i32 1248, i32 1255, i32 1262, i32 1269, i32 1276, i32 1283, i32 1290, i32 1297, i32 1304, i32 1311, i32 1318, i32 1325, i32 1332, i32 1339, i32 1346, i32 1353, i32 1360, i32 1367, i32 1374, i32 1381, i32 1388, i32 1395, i32 1402, i32 1409, i32 1416, i32 1423, i32 1430, i32 1437, i32 1444, i32 1451, i32 1458, i32 1465, i32 1472, i32 1479, i32 1486, i32 1493, i32 1500, i32 1507, i32 1514, i32 1521, i32 1528, i32 1535, i32 1542, i32 1549, i32 1556, i32 1563, i32 1570, i32 1577, i32 1584, i32 1591, i32 1598, i32 1605, i32 1612, i32 1619, i32 1626, i32 1633, i32 1640, i32 1647, i32 1654, i32 1661, i32 1668, i32 1675, i32 1682, i32 1689, i32 1696, i32 1703, i32 1710, i32 1717, i32 1724, i32 1731, i32 1738, i32 1745, i32 1752, i32 1759, i32 1766, i32 1773, i32 1780, i32 1787], align 4

define void @constSelect(ptr addrspace(1) nocapture noundef writeonly align 4 "air-buffer-no-alias" %0, ptr addrspace(2) nocapture noundef readonly align 4 "air-buffer-no-alias" %1, i32 noundef %2) local_unnamed_addr #0 {
entry:
  %i = zext i32 %2 to i64
  %x = and i64 %i, 255
  %c = icmp eq i64 %x, 7
  %a = getelementptr inbounds [256 x i32], ptr addrspace(2) @tA, i64 0, i64 %x
  %b = getelementptr inbounds [256 x i32], ptr addrspace(2) @tB, i64 0, i64 %x
  %s = select i1 %c, ptr addrspace(2) %a, ptr addrspace(2) %b
  %s1 = getelementptr inbounds i32, ptr addrspace(2) %s, i64 0
  %v = load i32, ptr addrspace(2) %s1, align 4
  %bp = getelementptr inbounds i32, ptr addrspace(2) %1, i64 %x
  %d = icmp ult i64 %x, 16
  %m = select i1 %d, ptr addrspace(2) %bp, ptr addrspace(2) %a
  %w = load i32, ptr addrspace(2) %m, align 4
  br i1 %d, label %l, label %r
l:
  %la = getelementptr inbounds i32, ptr addrspace(2) %a, i64 1
  br label %j
r:
  br label %j
j:
  %p = phi ptr addrspace(2) [ %la, %l ], [ %b, %r ]
  %u = load i32, ptr addrspace(2) %p, align 4
  %t0 = add i32 %v, %w
  %t1 = add i32 %t0, %u
  %o = getelementptr inbounds i32, ptr addrspace(1) %0, i64 %i
  store i32 %t1, ptr addrspace(1) %o, align 4
  ret void
}

attributes #0 = { convergent mustprogress nounwind }

!air.kernel = !{!1}
!1 = !{ptr @constSelect, !2, !3}
!2 = !{}
!3 = !{!4, !5, !6}
!4 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"out"}
!5 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 2, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"k"}
!6 = !{i32 2, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"gid"}
