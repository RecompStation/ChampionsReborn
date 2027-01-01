
function downloadPlatform(browser) {
  const ua = browser.userAgent || '';
  const platform = browser.userAgentData?.platform || browser.platform || '';
  if (browser.userAgentData?.mobile || /Android|CrOS|iPhone|iPad|iPod|Windows Phone|Mobile|i[3-6]86|aarch64|armv/i.test(ua + ' ' + platform)) return null;
  if (/^Win/i.test(platform) || (!platform && /Windows NT/i.test(ua))) return 'Windows';
  if (/^(Linux|SteamOS)/i.test(platform) || (!platform && /Linux|SteamOS/i.test(ua))) return 'Linux';
  return null;
}
const detected = downloadPlatform(navigator);
if (detected) {
  const button = document.getElementById('platform-download');
  const target = detected === 'Windows' ? '.primary' : ':not(.primary)';
  const link = document.querySelector('#download .btn' + target);
  if (link && link.href.includes("/download/")) {
    button.href = link.href;
    button.querySelector('span').textContent = 'Download for ' + detected;
    button.removeAttribute('data-modal');
  }
}

let i=0;const names=['Hall','War','Faydwer','Fear','Disease','Hate'];function change(step){i=(i+step+6)%6;document.querySelector('.art').style.setProperty('--portrait','url('+names[i]+'Hero.webp)');document.querySelector('.hero').style.setProperty('--bg','url('+names[i]+'.webp)');document.querySelector('.dots').innerHTML=names.map((n,j)=>'<i class="'+(j===i?'on':'')+'"></i>').join('')}change(0)
document.querySelectorAll('dialog').forEach(d=>{d.insertAdjacentHTML('afterbegin','<button class="close" aria-label="Close">×</button>');d.querySelector('button').onclick=()=>d.close();d.onclose=()=>d.querySelector('video')?.pause()})
document.querySelectorAll('[data-modal]').forEach(b=>b.onclick=e=>{e.preventDefault();let d=document.getElementById(b.dataset.modal);d.showModal();d.querySelector('video')?.play()})
