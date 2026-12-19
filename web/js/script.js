function abrirLogin() {
    document.getElementById('modalLogin').style.display = 'flex';
}

function fecharLogin() {
    document.getElementById('modalLogin').style.display = 'none';
}

function abrirVideo(caminho, titulo) {
    const modal = document.getElementById('modalVideo');
    const player = document.getElementById('playerModalVideo');
    const tituloEl = document.getElementById('tituloModalVideo');

    tituloEl.textContent = titulo;
    player.src = caminho;
    modal.style.display = 'flex';
    player.play();
}

function fecharVideo() {
    const modal = document.getElementById('modalVideo');
    const player = document.getElementById('playerModalVideo');

    player.pause();
    player.src = '';
    modal.style.display = 'none';
}

function fecharVideoFora(event) {
    if (event.target.id === 'modalVideo') {
        fecharVideo();
    }
}