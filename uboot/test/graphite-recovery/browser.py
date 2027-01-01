"""Offline browser integration test against the actual embedded recovery page."""
import argparse, hashlib, json, tempfile
from pathlib import Path
from urllib.parse import urlparse
from playwright.sync_api import sync_playwright
ap=argparse.ArgumentParser()
ap.add_argument('--chromium', required=True)
ap.add_argument('--screens',type=Path,required=True)
args=ap.parse_args()
args.screens.mkdir(parents=True,exist_ok=True)
html=(Path(__file__).resolve().parents[2]/'net/lwip/httpd-page.html').read_bytes()
data=b'\xa5'*8192
sha=hashlib.sha256(data).hexdigest()
with sync_playwright() as pw:
    browser=pw.chromium.launch(headless=True, executable_path=args.chromium, args=['--no-sandbox','--disable-gpu'])
    for width in [1440,390]:
        ctx=browser.new_context(viewport={'width':width,'height':1000}, locale='zh-CN',accept_downloads=True)
        pg=ctx.new_page();errors=[];posts=[];pg.on('pageerror',lambda e:errors.append(str(e)))
        pg.on('dialog',lambda d:d.accept())
        vol=[{'target':x,'size':262144,'kind':'ubi'} for x in ['bosa','ri']]
        model='Nokia XG-040G-MD'
        lay={'board':'nokia,xg-040g-md-ubi','soc':'Airoha AN7581','supported':True,'variant':'unspecified','reason':'existing-ubi','system_upgrade_ready':True,'ubi':{'attached':True,'size':268304384},'nand':{'bytes':268435456,'page':2048,'erase':131072},'board_data':[{'name':n['target'],'declared_size':262144,'declared_type':'dynamic','actual':{'used_bytes':380928,'reserved_pebs':3,'usable_leb_size':126976}} for n in vol]}
        stat={'phase':'idle','state':'idle','id':0,'busy':False,'code':0}
        def route(r):
            url=urlparse(r.request.url);path=url.path
            assert url.hostname=='fixture.invalid'
            if path=='/': return r.fulfill(body=html,content_type='text/html; charset=utf-8')
            if path=='/api/v1/device': resp={'layout':lay,'board':lay['board'],'session_id':'s','layout_id':'l'}
            elif path=='/api/device': resp={'model':model,'version':'U-Boot 2026.07-00006-g87331b1e1234 (Dec 31 2026 - 05:27:12 +0000)','ram_bytes':536870912,'flash_bytes':268435456,'ubi':True,'rebuild':True,'board_data':vol}
            elif path=='/api/storage': resp={'targets':vol}
            elif path=='/api/v1/status' or path=='/api/task': resp=stat
            elif path=='/api/v1/task':
                payload=r.request.post_data_json;posts.append(payload['operation'])
                assert payload['operation']=='backup'
                stat.update(id=4,download_id=4,download_size=len(data),state='done');resp={'id':4}
            elif path==f'/api/v1/download/4/0/{len(data)}':
                stat.update(backup_id=4,backup_sha256=sha,backup_size=len(data),backup_streamed=len(data));return r.fulfill(body=data,content_type='application/octet-stream')
            elif path=='/api/upload':
                assert r.request.post_data_buffer==data
                stat.update(upload_id=5,upload_sha256=sha);resp={'upload_id':5}
            elif path=='/api/v1/preflight':
                payload=r.request.post_data_json;posts.append('review:'+payload['operation'])
                assert payload['backup_sha256']==sha and payload['backup_saved']==1
                if payload['operation']=='system-upgrade':
                    assert payload['target_variant']=='standard' and payload['upload_sha256']==sha;resp={'preflight_id':6}
                else: resp={'first_install_execute':False,'preflight_id':0}
            else: raise AssertionError(path)
            r.fulfill(json=resp)
        pg.route('**/*',route);pg.goto('http://fixture.invalid/')
        pg.wait_for_function("!document.getElementById('goBackup').disabled")
        assert pg.locator('#boardSummary').inner_text().count('372.0 KiB')==2
        assert pg.locator('#version').inner_text()=='U-Boot 2026.07 · 87331b1e · Dec 31 2026'
        assert '05:27:12' in pg.locator('#version').get_attribute('title')
        assert pg.locator('[data-t=version]').evaluate('(e)=>getComputedStyle(e).whiteSpace')=='nowrap'
        assert not posts and not pg.locator('#bl2Button').is_visible()
        assert pg.evaluate('document.documentElement.scrollWidth <= innerWidth')
        pg.screenshot(path=str(args.screens/f'graphite-recovery-{width}.png'),full_page=True)
        pg.locator('[data-tab=backup]').click();assert pg.locator('#safeBackupButton').is_visible()
        pg.locator('[data-tab=advanced]').click();assert not pg.locator('#bl2Button').is_visible()
        pg.locator('#language').click();assert pg.locator('#pageTitle').inner_text()=='Advanced'
        pg.locator('#language').click();pg.locator('[data-tab=flash]').click()
        pg.locator('#compareBackup').click();assert '先下载' in pg.locator('#digestResult').inner_text()
        lay['nand']['bytes']=len(data)
        with pg.expect_download() as dl:pg.locator('#goBackup').click()
        assert Path(dl.value.path()).read_bytes()==data
        pg.wait_for_function("!document.getElementById('reviewUpgrade').disabled")
        pg.locator('#safeBackupDigest').fill(sha);pg.locator('#compareBackup').click()
        assert '一致' in pg.locator('#digestResult').inner_text()
        pg.locator('#safeSaved').check();pg.locator('#safeStandard').check()
        pg.locator('#safeImage').set_input_files({'name':'test.itb','mimeType':'application/octet-stream','buffer':data})
        pg.locator('#safeImageDigest').fill('0'*64);pg.locator('#reviewUpgrade').click()
        pg.wait_for_function("document.getElementById('output').textContent.includes('不匹配')")
        assert posts==['backup']
        pg.locator('#safeImageDigest').fill(sha);pg.locator('#reviewUpgrade').click()
        pg.wait_for_function("document.getElementById('safeReviewResult').textContent.includes('Flasher')")
        pg.locator('#flash details summary').click();pg.locator('#safeOriginal').check();pg.locator('#reviewFirst').click()
        pg.wait_for_function("document.getElementById('safeReviewResult').textContent.includes('首次')")
        assert posts==['backup','review:system-upgrade','review:first-install-rebuild']
        assert not errors,errors
        print(f'PASS {width}: read-only load, tabs, locale, downloaded exact bytes, wrong and matching hashes, two preflights, no write job')
        ctx.close()
    browser.close()
