mod ubi;
fn main() {
 let a:Vec<String>=std::env::args().collect();
 let fip=std::fs::read(&a[1]).unwrap();
 let b=ubi::build_bootstrap(&fip,ubi::Geometry{erase_size:0x20000,page_size:0x800},0x47524150).unwrap();
 println!("FIP bytes={} FIP PEBs={} total PEBs={} physical region end={:#x}", fip.len(), b.fip_pebs, b.total_pebs, (b.total_pebs+1)*0x20000);
 assert_eq!(b.fip_pebs,fip.len().div_ceil(126976));
 assert_eq!(b.total_pebs,b.fip_pebs+3);
 std::fs::write(&a[2],b.image).unwrap();
}
